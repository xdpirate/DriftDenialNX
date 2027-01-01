// MITM of the `hid` service.
//
// How it works (same idea as hid-mitm / sys-hidplus):
//   Every process gets its input from a 0x40000-byte shared-memory block handed out by
//   hid:IAppletResource::GetSharedMemoryHandle. The block is read-only to clients, so
//   we cannot edit it in place. Instead, for each client we
//     1. let the real hid create the real IAppletResource for that client,
//     2. map the real shared memory (read-only),
//     3. create our own shared memory and keep it updated from the real one, with the
//        stick values run through the deadzone filter,
//     4. hand the *client* the handle of OUR shared memory.
//   Every other hid command is forwarded to the real service untouched. If anything
//   in our setup fails, the client simply gets the real handle (fail open).
#pragma once
#include "dz_stratosphere.hpp"
#include "dz_runtime.hpp"

/* ---- hid:IAppletResource (only command 0 exists) ---- */
#define AMS_DZ_APPLET_RESOURCE_INTERFACE_INFO(C, H) \
    AMS_SF_METHOD_INFO(C, H, 0, Result, GetSharedMemoryHandle, (sf::OutCopyHandle out), (out))

AMS_SF_DEFINE_INTERFACE(ams::mitm::dzhid, IAppletResource, AMS_DZ_APPLET_RESOURCE_INTERFACE_INFO, 0x6E1D5A31)

/* ---- hid (we only override command 0, CreateAppletResource; the rest is forwarded) ---- */
#define AMS_DZ_HID_MITM_INTERFACE_INFO(C, H) \
    AMS_SF_METHOD_INFO(C, H, 0, Result, CreateAppletResource, (sf::Out<sf::SharedPointer<ams::mitm::dzhid::IAppletResource>> out, const sf::ClientProcessId &client_pid), (out, client_pid))

AMS_SF_DEFINE_MITM_INTERFACE(ams::mitm::dzhid, IHidMitmInterface, AMS_DZ_HID_MITM_INTERFACE_INFO, 0x2B7C9E04)

namespace ams::mitm::dzhid {

    class HidMitmService : public sf::MitmServiceImplBase {
        public:
            HidMitmService(std::shared_ptr<::Service> &&s, const sm::MitmProcessInfo &c) : sf::MitmServiceImplBase(std::forward<std::shared_ptr<::Service>>(s), c) { /* ... */ }

            /* Only applications and homebrew (hbl) are intercepted. System modules and
             * applets (home menu, overlays, ...) keep seeing the real, unfiltered input. */
            /* NRO forwarders (Sphaira 0.9+, switch-nsp-forwarder) are installed as applications, but with
             * title ids in 0x05xxxxxxxxxxxxxx, outside the range ncm::IsApplicationId accepts. They run
             * as normal application processes, so they are intercepted too. */
            static constexpr bool IsForwarderId(u64 id) { return (id >> 56) == 0x05; }

            static bool ShouldMitm(const sm::MitmProcessInfo &client_info) {
                const bool r = ncm::IsApplicationId(client_info.program_id) || IsForwarderId(client_info.program_id.value) || client_info.override_status.IsHbl();
                dzrt::Crumb(r ? "A0 ShouldMitm YES, program(low32)" : "A0 ShouldMitm no, program(low32)", static_cast<int>(client_info.program_id.value & 0xFFFFFFFF));
                return r;
            }

            /* Wire format of hid:CreateAppletResource is ONE 8-byte raw value (the client's aruid) plus the
             * pid in the HIPC header. libstratosphere can only model "pid in the header" as a type that
             * also occupies 8 raw bytes, so we declare just a ClientProcessId (it takes over the raw slot,
             * overwriting the aruid with the pid) and read the real aruid out of the request still sitting
             * in the TLS message buffer. Declaring an extra u64 made the size check reject every request. */
            Result CreateAppletResource(sf::Out<sf::SharedPointer<IAppletResource>> out, const sf::ClientProcessId &client_pid);
    };
    static_assert(IsIHidMitmInterface<HidMitmService>);

}
