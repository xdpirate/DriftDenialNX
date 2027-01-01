#include "hid_mitm_service.hpp"
#include "hid_shim.h"
#include "dz_runtime.hpp"
#include "dz_filter.hpp"
#include <atomic>

namespace ams::mitm::dzhid {

    namespace {

        static_assert(sizeof(HidSharedMemory) == 0x40000, "libnx HidSharedMemory layout changed");

        constexpr size_t MaxFilteredClients = 6;
        constexpr size_t ThreadStackSize    = 0x3000;
        constexpr s64    UpdateIntervalUs   = 5000;  /* ~200 Hz, the same rate the HID module itself updates at; each tick copies up to 256 KB per client */

        /* Npad array order in shared memory (see libnx _hidGetNpadInternalState):
         * No1..No8 = 0-7, Handheld = 8, Other = 9. The Switch Lite's built-in controls
         * are the Handheld npad. */
        constexpr int NpadCount         = 10;
        constexpr int NpadHandheldIndex = 8;
        static_assert(NpadHandheldIndex == ::dz::PadHandheld, "npad index mismatch");

        alignas(os::ThreadStackAlignment) u8 g_stacks[MaxFilteredClients][ThreadStackSize];
        std::atomic<bool> g_slot_used[MaxFilteredClients];

        int AcquireSlot() {
            for (size_t i = 0; i < MaxFilteredClients; i++) {
                bool expected = false;
                if (g_slot_used[i].compare_exchange_strong(expected, true)) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }

        /* All lifos are the same type; filter every ring entry that carries stick data.
         * Firmware mirrors a controller's sticks into several style lifos (a Joy-Con pair shows up in
         * joy_dual, a single Joy-Con in joy_left/joy_right, a Pro Controller in full_key, the built-in
         * controls in handheld ...), so we filter all of them rather than guessing which one a game reads. */
        void FilterLifo(HidNpadCommonLifo &lifo, const ::dz::PadConfig &p) {
            for (auto &entry : lifo.storage) {
                /* Per stick: deadzone -> (smooth edge) -> saturation point -> negative deadzone. */
                ::dz::FilterStick(entry.state.analog_stick_l.x, entry.state.analog_stick_l.y, p.left,  p.rescale_left, p.sat_left,  p.curve_left,  p.neg_left,  p.snap_left);
                ::dz::FilterStick(entry.state.analog_stick_r.x, entry.state.analog_stick_r.y, p.right, p.rescale_right, p.sat_right, p.curve_right, p.neg_right, p.snap_right);
            }
        }

        void FilterNpadEntry(HidNpadSharedMemoryEntry &e, const ::dz::PadConfig &p) {
            HidNpadInternalState &st = e.internal_state;
            FilterLifo(st.full_key_lifo,   p);
            FilterLifo(st.handheld_lifo,   p);
            FilterLifo(st.joy_dual_lifo,   p);
            FilterLifo(st.joy_left_lifo,   p);
            FilterLifo(st.joy_right_lifo,  p);
            FilterLifo(st.system_ext_lifo, p);
        }

        /* One of these exists per client process that obtained an applet resource. */
        class AppletResource {
            private:
                Service        m_real_resource;     /* real hid IAppletResource for this client */
                Handle         m_real_handle;       /* copy handle to the real shared memory */
                SharedMemory   m_real_shmem{};
                SharedMemory   m_fake_shmem{};
                os::ThreadType m_thread{};
                HidNpadSharedMemoryEntry m_scratch{};  /* staging area, used only by the update thread */
                int            m_slot = -1;
                int            m_profile = -1;      /* game profile slot (dzrt::AcquireProfile), -1 = none */
                bool           m_have_real_shmem = false;
                bool           m_have_fake_shmem = false;
                bool           m_filtering       = false;
                std::atomic<bool> m_stop{false};
            private:
                static void ThreadEntry(void *arg) { static_cast<AppletResource *>(arg)->UpdateLoop(); }

                void UpdateLoop() {
                    const u8 *src = static_cast<const u8 *>(m_real_shmem.map_addr);
                    u8       *dst = static_cast<u8 *>(m_fake_shmem.map_addr);

                    constexpr size_t NpadOffset = offsetof(HidSharedMemory, npad);
                    constexpr size_t EntrySize  = sizeof(HidNpadSharedMemoryEntry);
                    constexpr size_t NpadSize   = EntrySize * NpadCount;
                    static_assert(sizeof(HidSharedMemory::npad) == NpadSize, "unexpected npad array layout");

                    bool last_active = false;
                    bool first = true;
                    while (!m_stop.load()) {
                        const dzrt::Settings s = dzrt::GetSettings(m_profile);
                        const bool filter_active = !s.passthrough && dzrt::AnyFilterConfigured(s);
                        if (first || filter_active != last_active) {
                            dzrt::Log("  slot %d: filter %s (handheld=%d/%d p1=%d/%d passthrough=%d)", m_slot,
                                      filter_active ? "ON" : "off", s.pad[NpadHandheldIndex].left, s.pad[NpadHandheldIndex].right,
                                      s.pad[0].left, s.pad[0].right, s.passthrough ? 1 : 0);
                            last_active = filter_active;
                            first = false;
                        }

                        /* Everything except the npad block is copied verbatim. */
                        std::memcpy(dst, src, NpadOffset);
                        std::memcpy(dst + NpadOffset + NpadSize, src + NpadOffset + NpadSize, sizeof(HidSharedMemory) - NpadOffset - NpadSize);

                        /* Npad entries: filtered in the scratch copy first, so the client
                         * never sees unfiltered stick values, not even for an instant. */
                        for (int i = 0; i < NpadCount; i++) {
                            const u8 *esrc = src + NpadOffset + i * EntrySize;
                            u8       *edst = dst + NpadOffset + i * EntrySize;

                            /* Entries 0..7 = Player 1..8 (Joy-Cons, Pro Controllers, ...), 8 = handheld /
                             * built-in controls, 9 = "other" (left untouched). Each has its own deadzones. */
                            const bool this_entry = (i < ::dz::PadCount) && dzrt::PadFilterActive(s.pad[i]);
                            if (filter_active && this_entry) {
                                std::memcpy(std::addressof(m_scratch), esrc, EntrySize);
                                FilterNpadEntry(m_scratch, s.pad[i]);
                                std::memcpy(edst, std::addressof(m_scratch), EntrySize);
                            } else {
                                std::memcpy(edst, esrc, EntrySize);
                            }
                        }

                        os::SleepThread(TimeSpan::FromMicroSeconds(UpdateIntervalUs));
                    }
                }

                bool TrySetupFiltering() {
                    dzrt::Crumb("C3a setup start");
                    m_slot = AcquireSlot();
                    if (m_slot < 0) {
                        return false;  /* out of thread slots */
                    }

                    /* Takes ownership of m_real_handle (closed by shmemClose). */
                    shmemLoadRemote(std::addressof(m_real_shmem), m_real_handle, sizeof(HidSharedMemory), Perm_R);
                    m_real_handle = INVALID_HANDLE;
                    m_have_real_shmem = true;
                    const Result mrc = shmemMap(std::addressof(m_real_shmem));
                    dzrt::Crumb("C3b map real shmem rc", static_cast<int>(mrc.GetValue()));
                    if (R_FAILED(mrc)) {
                        return false;
                    }

                    const Result crc = shmemCreate(std::addressof(m_fake_shmem), sizeof(HidSharedMemory), Perm_Rw, Perm_R);
                    dzrt::Crumb("C4a create fake shmem rc", static_cast<int>(crc.GetValue()));
                    if (R_FAILED(crc)) {
                        return false;
                    }
                    m_have_fake_shmem = true;
                    const Result frc = shmemMap(std::addressof(m_fake_shmem));
                    dzrt::Crumb("C4b map fake shmem rc", static_cast<int>(frc.GetValue()));
                    if (R_FAILED(frc)) {
                        return false;
                    }

                    /* Prime the fake memory once so the client never sees zeros. */
                    std::memcpy(m_fake_shmem.map_addr, m_real_shmem.map_addr, sizeof(HidSharedMemory));

                    R_ABORT_UNLESS(os::CreateThread(std::addressof(m_thread), ThreadEntry, this, g_stacks[m_slot], ThreadStackSize, os::DefaultThreadPriority));
                    os::SetThreadNamePointer(std::addressof(m_thread), "dz.update");
                    os::StartThread(std::addressof(m_thread));
                    dzrt::Crumb("C5 update thread started");
                    return true;
                }
            public:
                /* Takes ownership of both the real resource session and the real shmem handle.
                 * Never fails: on any problem we fall back to handing out the real handle. */
                AppletResource(const Service &real_resource, Handle real_handle, u64 profile_program_id) : m_real_resource(real_resource), m_real_handle(real_handle) {
                    /* A game's own profile (if it has one) replaces the global settings for this session. */
                    m_profile = dzrt::AcquireProfile(profile_program_id);
                    m_filtering = TrySetupFiltering();
                    dzrt::Log("  -> %s", m_filtering ? "filtering active" : "FALLBACK to real shmem");
                    dzrt::SessionOpened(m_filtering);
                }

                ~AppletResource() {
                    dzrt::SessionClosed(m_filtering);
                    if (m_filtering) {
                        m_stop.store(true);
                        os::WaitThread(std::addressof(m_thread));
                        os::DestroyThread(std::addressof(m_thread));
                    }
                    if (m_slot >= 0) {
                        g_slot_used[m_slot].store(false);
                    }
                    dzrt::ReleaseProfile(m_profile);
                    if (m_have_fake_shmem) {
                        shmemClose(std::addressof(m_fake_shmem));
                    }
                    if (m_have_real_shmem) {
                        shmemClose(std::addressof(m_real_shmem));
                    }
                    if (m_real_handle != INVALID_HANDLE) {
                        svcCloseHandle(m_real_handle);
                    }
                    serviceClose(std::addressof(m_real_resource));
                }

                /* IAppletResource::GetSharedMemoryHandle */
                Result GetSharedMemoryHandle(sf::OutCopyHandle out) {
                    /* Both handles stay owned by us (managed = false). */
                    /* Fallback: hand out the real handle (it now lives in m_real_shmem, or is still m_real_handle). */
                    const Handle real = m_have_real_shmem ? m_real_shmem.handle : m_real_handle;
                    out.SetValue(m_filtering ? m_fake_shmem.handle : real, false);
                    R_SUCCEED();
                }
        };
        static_assert(IsIAppletResource<AppletResource>);

    }

    Result HidMitmService::CreateAppletResource(sf::Out<sf::SharedPointer<IAppletResource>> out, const sf::ClientProcessId &client_pid) {
        /* Recover the aruid from the untouched request in the TLS message buffer. */
        u64 aruid = 0;
        bool have_aruid = false;
        {
            const HipcParsedRequest req = hipcParseRequest(armGetTls());
            const uintptr_t raw = (reinterpret_cast<uintptr_t>(req.data.data_words) + 0xF) & ~static_cast<uintptr_t>(0xF);
            if (req.meta.num_data_words * sizeof(u32) >= 0x18) {
                std::memcpy(std::addressof(aruid), reinterpret_cast<const void *>(raw + 0x10), sizeof(aruid));
                have_aruid = true;
            }
        }
        if (!have_aruid) {
            dzrt::Crumb("C0x request too small to hold aruid, forwarding");
            R_THROW(sm::mitm::ResultShouldForwardToSession());
        }

        /* Fail open at every step: if anything about our own handling goes wrong, ask the
         * framework to forward the client's original request to the real hid untouched, so a
         * problem here costs the deadzone filter but never the game. */
        const u64 pid = client_pid.GetValue().value;
        dzrt::Crumb("C0 CreateAppletResource entered, pid", static_cast<int>(pid));
        dzrt::Log("CreateAppletResource pid=%llu program=%016llx aruid=%llx", static_cast<unsigned long long>(pid),
                  static_cast<unsigned long long>(m_client_info.program_id.value), static_cast<unsigned long long>(aruid));

        /* Forward to the real hid so it creates the resource for THIS client's aruid,
         * carrying the client's (not our) process id. */
        Service real{};
        Result rc = hidShimCreateAppletResource(m_forward_service.get(), std::addressof(real), aruid, pid);
        dzrt::Crumb("C1 real CreateAppletResource rc", static_cast<int>(rc.GetValue()));
        if (R_FAILED(rc)) {
            dzrt::Log("  real CreateAppletResource failed: module=%d desc=%d -> pass through", rc.GetModule(), rc.GetDescription());
            R_THROW(sm::mitm::ResultShouldForwardToSession());
        }

        Handle real_handle = INVALID_HANDLE;
        rc = hidShimGetSharedMemoryHandle(std::addressof(real), std::addressof(real_handle));
        if (R_FAILED(rc)) {
            dzrt::Log("  real GetSharedMemoryHandle failed: module=%d desc=%d -> pass through", rc.GetModule(), rc.GetDescription());
            serviceClose(std::addressof(real));
            R_THROW(sm::mitm::ResultShouldForwardToSession());
        }

        dzrt::Crumb("C2 real GetSharedMemoryHandle ok");
        const sf::cmif::DomainObjectId target_object_id{serviceGetObjectId(std::addressof(real))};
        /* Homebrew (the config app, whatever title it runs under) always uses the global settings. */
        const u64 profile_id = m_client_info.override_status.IsHbl() ? 0 : m_client_info.program_id.value;
        auto obj = sf::CreateSharedObjectEmplaced<IAppletResource, AppletResource>(real, real_handle, profile_id);
        dzrt::Crumb("C6 AppletResource created");
        out.SetValue(std::move(obj), target_object_id);
        dzrt::Crumb("C7 returning to client");
        R_SUCCEED();
    }

}
