// DriftDenialNX sysmodule entry point.
// Current Atmosphere system modules do not define main()/__appInit themselves:
// libstratosphere provides them and calls ams::init::* and ams::Main() below.
#include "dz_stratosphere.hpp"
#include "hid_mitm_service.hpp"
#include "dz_runtime.hpp"
#include "dz_control_service.hpp"

namespace ams {

    namespace {

        /* sf objects allocate through malloc, which libstratosphere backs with this buffer. */
        constexpr size_t MallocBufferSize = 256_KB;   /* kept small: Atmosphere 1.12+ leaves little memory for custom modules */
        alignas(os::MemoryPageSize) constinit u8 g_malloc_buffer[MallocBufferSize];

        enum PortIndex {
            PortIndex_HidMitm,
            PortIndex_Control,
            PortIndex_Count,
        };

        constexpr sm::ServiceName HidMitmServiceName = sm::ServiceName::Encode("hid");
        constexpr sm::ServiceName ControlServiceName = sm::ServiceName::Encode("dz:cfg");
        constexpr size_t          ControlMaxSessions = 2;

        struct ServerOptions {
            static constexpr size_t PointerBufferSize   = 0x800;
            static constexpr size_t MaxDomains          = 0x10;
            static constexpr size_t MaxDomainObjects    = 0x100;
            static constexpr bool CanDeferInvokeRequest = false;
            static constexpr bool CanManageMitmServers  = true;
        };

        /* One session per intercepted process (+ their applet resource objects). */
        constexpr size_t MaxSessions = 0x20;

        class ServerManager final : public sf::hipc::ServerManager<PortIndex_Count, ServerOptions, MaxSessions> {
            private:
                virtual Result OnNeedsToAccept(int port_index, Server *server) override;
        };

        ServerManager g_server_manager;

        Result ServerManager::OnNeedsToAccept(int port_index, Server *server) {
            switch (port_index) {
                case PortIndex_HidMitm: {
                    /* Acknowledge the mitm session. */
                    std::shared_ptr<::Service> fsrv;
                    sm::MitmProcessInfo client_info;
                    server->AcknowledgeMitmSession(std::addressof(fsrv), std::addressof(client_info));
                    dzrt::Crumb("A1 mitm session acknowledged, pid", static_cast<int>(client_info.process_id.value));
                    auto svc = sf::CreateSharedObjectEmplaced<mitm::dzhid::IHidMitmInterface, mitm::dzhid::HidMitmService>(decltype(fsrv)(fsrv), client_info);
                    dzrt::Crumb("A2 service object created");
                    const Result arc = this->AcceptMitmImpl(server, std::move(svc), fsrv);
                    dzrt::Crumb("A3 AcceptMitmImpl rc", static_cast<int>(arc.GetValue()));
                    R_RETURN(arc);
                }
                case PortIndex_Control:
                    R_RETURN(this->AcceptImpl(server, sf::CreateSharedObjectEmplaced<dzctl::IControlService, dzctl::ControlService>()));
                AMS_UNREACHABLE_DEFAULT_CASE();
            }
        }

    }

    namespace init {

        void InitializeSystemModule() {
            /* Initialize our connection to sm. */
            R_ABORT_UNLESS(sm::Initialize());

            /* Breadcrumbs: tell the person how far startup got (boot.txt on the SD card). */
            R_ABORT_UNLESS(::fsInitialize());

            /* Find out whether diagnostics logging is enabled before writing anything. */
            dzrt::EarlyReadConfig();
            dzrt::Startup("process start: sm ok, fs ok, pid", static_cast<int>(os::GetCurrentProcessId().value));

            /* Initialize fs. Auto-abort off: a missing config file must be an error code,
             * not a crash. */
            fs::InitializeForSystem();
            fs::SetEnabledAutoAbort(false);
            dzrt::Startup("2 fs initialized");

            /* Deliberately no ams::CheckApiVersion(): it aborts the process (silently, no crash
             * report) if the installed Atmosphere is older than the one we were built against,
             * and it needs an SMC. A version mismatch is reported in the log instead. */
        }

        void FinalizeSystemModule() { /* ... */ }

        void Startup() {
            /* Initialize the global malloc allocator. */
            init::InitializeAllocator(g_malloc_buffer, sizeof(g_malloc_buffer));
            dzrt::Startup("3 allocator ready");
        }

    }

    void Main() {
        os::SetThreadNamePointer(os::GetCurrentThread(), "dz.main");
        dzrt::Startup("4 Main entered");

        /* Start the config thread (it reads the settings when asked to, it does not poll the files). */
        dzrt::StartConfigThread();

        dzrt::Startup("5 config thread started");
        dzrt::Log("main started");

        /* Intercept hid. Never abort on failure: a dead sysmodule must not take the console
         * down with it.
         *  - Early in boot hid may not have registered with sm yet, so retry for a while.
         *  - If a mitm for hid already exists (a second copy of this module was launched), exit quietly. */
        dzrt::Startup("6 registering hid mitm");
        Result rc = ResultSuccess();
        for (int attempt = 0; attempt < 240; attempt++) {
            rc = g_server_manager.RegisterMitmServer<mitm::dzhid::HidMitmService>(PortIndex_HidMitm, HidMitmServiceName);
            if (R_SUCCEEDED(rc) || sm::ResultAlreadyRegistered::Includes(rc)) {
                break;
            }
            if (attempt < 3 || attempt % 20 == 0) {
                dzrt::Startup("   register attempt failed, rc", static_cast<int>(rc.GetValue()));
            }
            if (attempt == 0) {
                dzrt::Log("RegisterMitmServer failed (module=%d desc=%d), retrying", rc.GetModule(), rc.GetDescription());
            }
            os::SleepThread(TimeSpan::FromMilliSeconds(500));
        }
        dzrt::Startup("7 register result (0 = ok)", static_cast<int>(rc.GetValue()));
        if (sm::ResultAlreadyRegistered::Includes(rc)) {
            dzrt::Log("hid mitm already installed by another instance: exiting");
            return;
        }
        if (R_FAILED(rc)) {
            dzrt::Log("RegisterMitmServer FAILED: module=%d desc=%d", rc.GetModule(), rc.GetDescription());
            for (;;) { os::SleepThread(TimeSpan::FromHours(1)); }
        }
        dzrt::Log("hid mitm registered");

        /* Our own tiny control service for the config app. Non-fatal if it fails. */
        {
            const Result crc = g_server_manager.RegisterServer(PortIndex_Control, ControlServiceName, ControlMaxSessions);
            dzrt::Log("dz:cfg register: module=%d desc=%d", crc.GetModule(), crc.GetDescription());
        }

        /* Service requests forever. */
        g_server_manager.LoopProcess();
    }

}
