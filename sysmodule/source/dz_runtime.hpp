// Live settings, refreshed from the SD card by a small background thread.
#pragma once
#include "dz_stratosphere.hpp"
#include "dz_config.hpp"
#include "dz_version.hpp"
#include <atomic>

namespace ams::dzrt {

struct Settings {
    ::dz::PadConfig pad[::dz::PadCount];
    bool passthrough;  // config app is open -> hand out raw input
};

void StartConfigThread();
// `profile` is a slot returned by AcquireProfile(), or -1. A game with a profile file gets that profile's
// settings INSTEAD of the ones in config.ini (no inheritance); every other session gets config.ini's.
Settings GetSettings(int profile = -1);

// A client session registers its program (title) id here, so the config thread keeps that game's profile
// (sdmc:/config/DriftDenialNX/games/<id>.ini) loaded and up to date. Returns a slot for GetSettings(), or -1
// if there is no free slot (the session then simply uses config.ini). Until the profile has been read
// (shortly after the session starts) and whenever the file does not exist, the global
// settings are used. ReleaseProfile() must be called once per successful AcquireProfile().
int  AcquireProfile(uint64_t program_id);
void ReleaseProfile(int slot);

// True if this controller has any filtering configured.
inline bool PadFilterActive(const ::dz::PadConfig &p) {
    return p.left > 0 || p.right > 0 || p.sat_left < ::dz::MaxSaturation || p.sat_right < ::dz::MaxSaturation || p.curve_left != 0 || p.curve_right != 0 || p.neg_left > 0 || p.neg_right > 0 || p.snap_left > 0 || p.snap_right > 0;
}

// True if any controller has a deadzone configured.
bool AnyFilterConfigured(const Settings &s);

// Reads config.ini once, straight through libnx fs, so the logging switch is known before
// anything else runs. Needs fsInitialize() only.
void EarlyReadConfig();

// Called (over IPC) by the config app while it is open: raw, unfiltered input is handed out
// for a short while afterwards so the app can show the real stick position. Memory only.
void NotifyPreview();

// Health information for the config app (command 1 of dz:cfg).
::dz::SysmoduleInfo GetInfo();
// A hid session was opened / closed (`filtering`: it is being filtered). For GetInfo() only.
// Asks the config thread to re-read config.ini and the profiles of the running games (the app calls this after it
// wrote something; the files are never polled).
void RequestReload();
void SessionOpened(bool filtering);
void SessionClosed(bool filtering);

// Diagnostics. All three are no-ops unless "logging=1" is set in config.ini (off by default, so the
// SD card sees no writes at all in normal use).
//   Crumb: synchronous breadcrumb appended to sdmc:/config/DriftDenialNX/boot.txt
//          (used for startup stages and session events).
//   Log:   buffered line for sdmc:/config/DriftDenialNX/log.txt (flushed by the config thread).
void Crumb(const char *msg, int value = 0);
//   Startup: startup progress, to startup.txt, which is rewritten at every process start (only while logging is on).
//          Each line is prefixed with the seconds since console boot, so a boot-time start shows small numbers.
void Startup(const char *msg, int value = 0);
void Log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

}  // namespace ams::dzrt
