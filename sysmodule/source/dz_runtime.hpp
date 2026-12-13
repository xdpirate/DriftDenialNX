// Live settings, refreshed from the SD card by a small background thread.
#pragma once
#include "dz_stratosphere.hpp"
#include "dz_config.hpp"
#include <atomic>

namespace ams::dzrt {

struct Settings {
    int  left[::dz::PadCount];
    int  right[::dz::PadCount];
    int  sat_left[::dz::PadCount];
    int  sat_right[::dz::PadCount];
    bool rescale;
    bool passthrough;  // config app is open -> hand out raw input
};

void StartConfigThread();
Settings GetSettings();

// True if any controller has a deadzone configured.
bool AnyFilterConfigured(const Settings &s);

// Reads config.ini once, straight through libnx fs, so the logging switch is known before
// anything else runs. Needs fsInitialize() only.
void EarlyReadConfig();

// Called (over IPC) by the config app while it is open: raw, unfiltered input is handed out
// for a short while afterwards so the app can show the real stick position. Memory only.
void NotifyPreview();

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
