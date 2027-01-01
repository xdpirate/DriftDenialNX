// Tiny IPC service "dz:cfg" used by the config app instead of a file on the SD card.
#pragma once
#include "dz_stratosphere.hpp"
#include "dz_runtime.hpp"
#include "dz_version.hpp"

/* Command 0: PreviewPing() -- "the config app is open, show it raw stick values".
 * Command 1: GetInfo() -- version and health of the sysmodule (shown on the app's Diagnostics page).
 * Command 2: ReloadConfig() -- the app changed config.ini or a game profile: read them again. */
#define AMS_DZ_CONTROL_INTERFACE_INFO(C, H) \
    AMS_SF_METHOD_INFO(C, H, 0, Result, PreviewPing, (), ()) \
    AMS_SF_METHOD_INFO(C, H, 1, Result, GetInfo, (ams::sf::Out<::dz::SysmoduleInfo> out), (out)) \
    AMS_SF_METHOD_INFO(C, H, 2, Result, ReloadConfig, (), ())

AMS_SF_DEFINE_INTERFACE(ams::dzctl, IControlService, AMS_DZ_CONTROL_INTERFACE_INFO, 0x5D3A1C77)

namespace ams::dzctl {

    class ControlService {
        public:
            Result PreviewPing() {
                dzrt::NotifyPreview();
                R_SUCCEED();
            }

            Result ReloadConfig() {
                dzrt::RequestReload();
                R_SUCCEED();
            }

            Result GetInfo(ams::sf::Out<::dz::SysmoduleInfo> out) {
                out.SetValue(dzrt::GetInfo());
                R_SUCCEED();
            }
    };
    static_assert(IsIControlService<ControlService>);

}
