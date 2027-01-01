// The version of DriftDenialNX. One place for the app and the sysmodule (the app compares the two on the
// Diagnostics page). Keep APP_VERSION in app/Makefile in sync.
#pragma once

#include <cstdint>
#include <cstdio>

#define DZ_VERSION_MAJOR 1
#define DZ_VERSION_MINOR 5
#define DZ_VERSION_PATCH 1
#define DZ_STR_(x) #x
#define DZ_STR(x) DZ_STR_(x)

namespace dz {

constexpr uint32_t VersionPacked = (DZ_VERSION_MAJOR << 16) | (DZ_VERSION_MINOR << 8) | DZ_VERSION_PATCH;
constexpr const char *VersionString = DZ_STR(DZ_VERSION_MAJOR) "." DZ_STR(DZ_VERSION_MINOR) "." DZ_STR(DZ_VERSION_PATCH);

inline void FormatVersion(char *out, size_t cap, uint32_t packed) {
    snprintf(out, cap, "%u.%u.%u", static_cast<unsigned>(packed >> 16), static_cast<unsigned>((packed >> 8) & 0xFF), static_cast<unsigned>(packed & 0xFF));
}

// What the sysmodule reports over IPC (command 1 of dz:cfg).
struct SysmoduleInfo {
    uint32_t version;     // VersionPacked of the sysmodule
    uint32_t sessions;    // hid sessions currently served (games, the app, other homebrew)
    uint32_t filtering;   // ... of which are being filtered
    uint32_t flags;       // InfoSdMounted | InfoConfigOk | InfoLogging
    uint32_t profiles;    // game profiles currently loaded
    uint32_t uptime_s;    // seconds since the sysmodule started
    uint32_t config_reads;  // successful config.ini reads since start
    uint32_t mem_used;    // bytes of memory the sysmodule process uses
    uint32_t mem_total;   // bytes of memory it may use
};
constexpr uint32_t InfoSdMounted = 1, InfoConfigOk = 2, InfoLogging = 4;

}  // namespace dz
