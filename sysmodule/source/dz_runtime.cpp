#include "dz_runtime.hpp"
#include "dz_config.hpp"
#include "dz_profile.hpp"
#include "dz_version.hpp"
#include <cstdarg>

namespace ams::dzrt {

namespace {

constexpr s64 PollIntervalMs      = 250;
constexpr s64 PreviewTimeoutMs    = 1500;  // raw passthrough lasts this long after the last preview tick

// One live copy of every controller's settings (each field is read and written on its own).
struct AtomicPad {
    std::atomic<int>  left{0}, right{0};
    std::atomic<int>  sat_left{::dz::MaxSaturation}, sat_right{::dz::MaxSaturation};   // 100 = saturation off
    std::atomic<int>  curve_left{0}, curve_right{0};                                   // 0 = response curve off
    std::atomic<int>  neg_left{0}, neg_right{0};                                       // 0 = negative deadzone off
    std::atomic<bool> rescale_left{true}, rescale_right{true};
    std::atomic<int>  snap_left{0}, snap_right{0};                                     // 0 = axis snap off
};
AtomicPad g_pad[::dz::PadCount];

// Game profiles: one slot per distinct game that currently has a session (a handful at most).
constexpr int MaxProfileSlots = 8;
struct ProfileSlot {
    std::atomic<u64>  id{0};         // program id of the game, 0 = free
    std::atomic<int>  refs{0};       // sessions using this slot
    std::atomic<bool> loaded{false}; // a profile file exists and has been read
    AtomicPad pad[::dz::PadCount];
};
ProfileSlot g_profile[MaxProfileSlots];
os::SdkMutex g_profile_mutex;   // protects slot (re)assignment only; reads of the settings are lock free
std::atomic<bool> g_logging{false};
std::atomic<u32>  g_sessions{0}, g_sessions_filtering{0};
std::atomic<bool> g_sd_mounted{false}, g_config_ok{false};
std::atomic<u32>  g_config_reads{0};
std::atomic<bool> g_reload{true};   // config.ini and the active game profiles must be (re)read: set at start, when a game opens a session, and by the app after it saved
s64 g_start_ns = 0;
std::atomic<s64>  g_preview_last_ns{0};  // time of the last PreviewPing from the config app (0 = never)

alignas(os::ThreadStackAlignment) u8 g_thread_stack[0x4000];
char g_cfg_buf[::dz::ConfigBufMax];   // scratch buffer for config.ini / profile files (config thread; EarlyReadConfig before it starts)
os::ThreadType g_thread;

constexpr size_t LogCap = 6144;
char g_log_buf[LogCap];
size_t g_log_len = 0;
bool g_log_dirty = false;
bool g_log_truncated = false;
os::SdkMutex g_log_mutex;

// Rewrites log.txt from the in-memory buffer (small, so a full rewrite is fine).
void FlushLog() {
    static_assert(LogCap <= ::dz::ConfigBufMax, "the log snapshot lives in the config thread's scratch buffer");
    char *const snapshot = g_cfg_buf;   // only the config thread flushes, and it is not using the buffer at that moment
    size_t len;
    {
        std::scoped_lock lk(g_log_mutex);
        if (!g_log_dirty) return;
        std::memcpy(snapshot, g_log_buf, g_log_len);
        len = g_log_len;
        g_log_dirty = false;
    }
    // libnx fs directly (independent of the "sdmc" mount used for the config).
    FsFileSystem sd;
    if (R_FAILED(fsOpenSdCardFileSystem(std::addressof(sd)))) { std::scoped_lock lk(g_log_mutex); g_log_dirty = true; return; }
    ON_SCOPE_EXIT { fsFsClose(std::addressof(sd)); };
    static_cast<void>(fsFsCreateDirectory(std::addressof(sd), "/config"));
    static_cast<void>(fsFsCreateDirectory(std::addressof(sd), "/config/DriftDenialNX"));
    const char *path = "/config/DriftDenialNX/log.txt";
    static_cast<void>(fsFsDeleteFile(std::addressof(sd), path));
    if (R_FAILED(fsFsCreateFile(std::addressof(sd), path, 0, 0))) { std::scoped_lock lk(g_log_mutex); g_log_dirty = true; return; }
    FsFile f;
    if (R_FAILED(fsFsOpenFile(std::addressof(sd), path, FsOpenMode_Write | FsOpenMode_Append, std::addressof(f)))) { std::scoped_lock lk(g_log_mutex); g_log_dirty = true; return; }
    static_cast<void>(fsFileWrite(std::addressof(f), 0, snapshot, len, FsWriteOption_Flush));
    fsFileClose(std::addressof(f));
}

// Reads a small file into buf. Returns bytes read, or -1 on any failure.
s64 ReadSmallFile(const char *path, char *buf, size_t cap) {
    fs::FileHandle file;
    if (R_FAILED(fs::OpenFile(std::addressof(file), path, fs::OpenMode_Read))) {
        return -1;
    }
    ON_SCOPE_EXIT { fs::CloseFile(file); };

    s64 size = 0;
    if (R_FAILED(fs::GetFileSize(std::addressof(size), file))) return -1;
    if (size > static_cast<s64>(cap - 1)) size = static_cast<s64>(cap - 1);

    if (R_FAILED(fs::ReadFile(file, 0, buf, static_cast<size_t>(size)))) return -1;
    buf[size] = '\0';
    return size;
}

// Copies the per-controller settings into one set of live atomics. Returns true if anything changed.
bool StorePads(AtomicPad *dst, const ::dz::Config &c) {
    bool changed = false;
    for (int i = 0; i < ::dz::PadCount; i++) {
        const ::dz::PadConfig &p = c.pad[i];
        AtomicPad &a = dst[i];
        if (p.left != a.left.load() || p.right != a.right.load() || p.sat_left != a.sat_left.load() || p.sat_right != a.sat_right.load() ||
            p.curve_left != a.curve_left.load() || p.curve_right != a.curve_right.load() || p.neg_left != a.neg_left.load() || p.neg_right != a.neg_right.load() ||
            p.rescale_left != a.rescale_left.load() || p.rescale_right != a.rescale_right.load() ||
            p.snap_left != a.snap_left.load() || p.snap_right != a.snap_right.load()) changed = true;
        a.left.store(p.left);
        a.right.store(p.right);
        a.sat_left.store(p.sat_left);
        a.sat_right.store(p.sat_right);
        a.curve_left.store(p.curve_left);
        a.curve_right.store(p.curve_right);
        a.neg_left.store(p.neg_left);
        a.neg_right.store(p.neg_right);
        a.rescale_left.store(p.rescale_left);
        a.rescale_right.store(p.rescale_right);
        a.snap_left.store(p.snap_left);
        a.snap_right.store(p.snap_right);
    }
    return changed;
}

void LogPads(const char *what, u64 id, const ::dz::Config &c) {
    char line[640];
    size_t n = 0;
    for (int i = 0; i < ::dz::PadCount && n + 40 < sizeof(line); i++) {
        const ::dz::PadConfig &p = c.pad[i];
        n += static_cast<size_t>(util::SNPrintf(line + n, sizeof(line) - n, "%s=%d/%d/%d/%d/%d/%d/%d/%d/%d/%d/%d/%d ", ::dz::PadKey(i), p.left, p.right, p.sat_left, p.sat_right, p.curve_left, p.curve_right, p.neg_left, p.neg_right, p.rescale_left ? 1 : 0, p.rescale_right ? 1 : 0, p.snap_left, p.snap_right));
    }
    if (id != 0) Log("%s %016llx (deadzone L/R, saturation L/R, curve L/R, negative L/R, rescale L/R, snap L/R): %s", what, static_cast<unsigned long long>(id), line);
    else         Log("%s (deadzone L/R, saturation L/R, curve L/R, negative L/R, rescale L/R, snap L/R): %s", what, line);
}

// Publishes a parsed config; logs when something changed (only if logging is on).
void Apply(const ::dz::Config &c) {
    g_logging.store(c.logging);
    if (StorePads(g_pad, c)) LogPads("config", 0, c);
}

// Reads the profile file of one slot (exact program id first, then the id with its low 12 bits cleared, which
// is the application id of a multi-program title). `buf` is the config thread's scratch buffer.
void LoadProfile(ProfileSlot &slot, char *buf, size_t cap) {
    const u64 id = slot.id.load();
    if (id == 0) return;
    char path[96];
    s64 n = -1;
    u64 used = id;
    ::dz::ProfilePath(path, sizeof(path), id);
    n = ReadSmallFile(path, buf, cap);
    if (n < 0 && (id & 0xFFF) != 0) {
        used = id & ~static_cast<u64>(0xFFF);
        ::dz::ProfilePath(path, sizeof(path), used);
        n = ReadSmallFile(path, buf, cap);
    }
    if (n < 0) {
        if (slot.loaded.exchange(false)) Log("profile %016llx removed, using config.ini", static_cast<unsigned long long>(id));
        return;
    }
    ::dz::Config c;
    ::dz::ParseConfig(buf, static_cast<size_t>(n), c);
    const bool changed = StorePads(slot.pad, c);
    if (!slot.loaded.exchange(true) || changed) LogPads("profile", used, c);
}

}  // namespace
void RetryStartupFlush();
namespace {

void ConfigThreadFunc(void *) {
    bool mounted = false;
    bool logged_mount = false;
    bool logged_mount_fail = false;

    for (;;) {
        if (g_logging.load()) FlushLog();
        RetryStartupFlush();
        if (!mounted) {
            // The SD card may not be ready right after boot: keep retrying quietly.
            const Result mrc = fs::MountSdCard("sdmc");
            mounted = R_SUCCEEDED(mrc);
            g_sd_mounted.store(mounted);
            if (!mounted && !logged_mount_fail) {
                logged_mount_fail = true;
                Log("MountSdCard failed: module=%d desc=%d (retrying)", mrc.GetModule(), mrc.GetDescription());
            }
        }

        if (mounted) {
            if (!logged_mount) { Log("sd card mounted"); logged_mount = true; }
            char *const buf = g_cfg_buf;

            // The files are only read when something asked for it (see g_reload): not on a timer.
            if (g_reload.exchange(false)) {
                const s64 n = ReadSmallFile(::dz::ConfigPath, buf, ::dz::ConfigBufMax);
                g_config_ok.store(n >= 0);
                if (n >= 0) {
                    g_config_reads.fetch_add(1);
                    ::dz::Config c;
                    ::dz::ParseConfig(buf, static_cast<size_t>(n), c);
                    Apply(c);
                } else {
                    // No config -> no filtering. Never leave a stale filter active if the file was deleted.
                    ::dz::Config c;
                    Apply(c);
                }

                // Profiles of the games that have a session right now.
                for (int i = 0; i < MaxProfileSlots; i++) {
                    if (g_profile[i].id.load() != 0 && g_profile[i].refs.load() > 0) LoadProfile(g_profile[i], buf, ::dz::ConfigBufMax);
                }
            }
        }

        os::SleepThread(TimeSpan::FromMilliSeconds(PollIntervalMs));
    }
}

}  // namespace

void Crumb(const char *msg, int value) {
    if (!g_logging.load()) return;
    FsFileSystem sd;
    if (R_FAILED(fsOpenSdCardFileSystem(std::addressof(sd)))) return;
    ON_SCOPE_EXIT { fsFsClose(std::addressof(sd)); };
    static_cast<void>(fsFsCreateDirectory(std::addressof(sd), "/config"));
    static_cast<void>(fsFsCreateDirectory(std::addressof(sd), "/config/DriftDenialNX"));
    const char *path = "/config/DriftDenialNX/boot.txt";
    static_cast<void>(fsFsCreateFile(std::addressof(sd), path, 0, 0));
    FsFile f;
    if (R_FAILED(fsFsOpenFile(std::addressof(sd), path, FsOpenMode_Write | FsOpenMode_Append, std::addressof(f)))) return;
    ON_SCOPE_EXIT { fsFileClose(std::addressof(f)); };
    s64 size = 0;
    if (R_FAILED(fsFileGetSize(std::addressof(f), std::addressof(size)))) return;
    if (size > 4096) { static_cast<void>(fsFileSetSize(std::addressof(f), 0)); size = 0; }
    char line[96];
    const int n = util::SNPrintf(line, sizeof(line), "%s %d\n", msg, value);
    if (n > 0) static_cast<void>(fsFileWrite(std::addressof(f), size, line, static_cast<size_t>(n), FsWriteOption_Flush));
}

// Startup progress goes to its own small file that is rewritten on every process start, so it
// always shows the most recent start (boot.txt wraps and loses it). Lines are kept in memory and
// written as soon as the SD card can be opened, because right after boot that can fail for a while.
namespace {
    constexpr size_t StartCap = 1536;
    char g_start_buf[StartCap];
    size_t g_start_len = 0;
    bool g_start_dirty = false;
    int  g_start_open_failures = 0;
    u32  g_start_last_rc = 0;
    os::SdkMutex g_start_mutex;

    void FlushStartup() {
        if (!g_logging.load()) return;
        char snapshot[StartCap + 96];
        size_t len;
        {
            std::scoped_lock lk(g_start_mutex);
            if (!g_start_dirty) return;
            std::memcpy(snapshot, g_start_buf, g_start_len);
            len = g_start_len;
            if (g_start_open_failures > 0) {
                const int n = util::SNPrintf(snapshot + len, 96, "(SD open failed %d time(s) before this, last rc 0x%x)\n", g_start_open_failures, g_start_last_rc);
                if (n > 0) len += static_cast<size_t>(n);
            }
        }
        FsFileSystem sd;
        const Result orc = fsOpenSdCardFileSystem(std::addressof(sd));
        if (R_FAILED(orc)) {
            std::scoped_lock lk(g_start_mutex);
            g_start_open_failures++;
            g_start_last_rc = orc.GetValue();
            return;
        }
        ON_SCOPE_EXIT { fsFsClose(std::addressof(sd)); };
        static_cast<void>(fsFsCreateDirectory(std::addressof(sd), "/config"));
        static_cast<void>(fsFsCreateDirectory(std::addressof(sd), "/config/DriftDenialNX"));
        const char *path = "/config/DriftDenialNX/startup.txt";
        static_cast<void>(fsFsDeleteFile(std::addressof(sd), path));
        if (R_FAILED(fsFsCreateFile(std::addressof(sd), path, 0, 0))) return;
        FsFile f;
        if (R_FAILED(fsFsOpenFile(std::addressof(sd), path, FsOpenMode_Write | FsOpenMode_Append, std::addressof(f)))) return;
        static_cast<void>(fsFileWrite(std::addressof(f), 0, snapshot, len, FsWriteOption_Flush));
        fsFileClose(std::addressof(f));
        std::scoped_lock lk(g_start_mutex);
        g_start_dirty = false;
    }
}

void RetryStartupFlush() { FlushStartup(); }

void Startup(const char *msg, int value) {
    /* Always buffered (a few dozen bytes); only written to the SD card while logging is on. */
    {
        std::scoped_lock lk(g_start_mutex);
        char line[112];
        const int n = util::SNPrintf(line, sizeof(line), "[%5ds] %s %d\n", static_cast<int>(os::GetSystemTick().ToTimeSpan().GetSeconds()), msg, value);
        if (n > 0 && g_start_len + static_cast<size_t>(n) < StartCap) {
            std::memcpy(g_start_buf + g_start_len, line, static_cast<size_t>(n));
            g_start_len += static_cast<size_t>(n);
            g_start_dirty = true;
        }
    }
    FlushStartup();
}

void Log(const char *fmt, ...) {
    if (!g_logging.load()) return;
    char line[160];
    std::va_list vl;
    va_start(vl, fmt);
    util::VSNPrintf(line, sizeof(line), fmt, vl);
    va_end(vl);

    std::scoped_lock lk(g_log_mutex);
    const size_t n = std::strlen(line);
    if (g_log_len + n + 1 >= LogCap) {
        if (!g_log_truncated) {
            g_log_truncated = true;
            const char *m = "[log full]\n";
            std::memcpy(g_log_buf + g_log_len, m, std::strlen(m));
            g_log_len += std::strlen(m);
            g_log_dirty = true;
        }
        return;
    }
    std::memcpy(g_log_buf + g_log_len, line, n);
    g_log_buf[g_log_len + n] = '\n';
    g_log_len += n + 1;
    g_log_dirty = true;
}

void StartConfigThread() {
    g_start_ns = os::GetSystemTick().ToTimeSpan().GetNanoSeconds();
    R_ABORT_UNLESS(os::CreateThread(std::addressof(g_thread), ConfigThreadFunc, nullptr,
                                    g_thread_stack, sizeof(g_thread_stack), os::DefaultThreadPriority));
    os::SetThreadNamePointer(std::addressof(g_thread), "dz.config");
    os::StartThread(std::addressof(g_thread));
}

static inline s64 NowNs() { return os::GetSystemTick().ToTimeSpan().GetNanoSeconds(); }

void RequestReload() { g_reload.store(true); }

void SessionOpened(bool filtering) {
    g_sessions.fetch_add(1);
    g_reload.store(true);   // a game (or program) starts using the controllers: pick up the current settings
    if (filtering) g_sessions_filtering.fetch_add(1);
}

void SessionClosed(bool filtering) {
    g_sessions.fetch_sub(1);
    if (filtering) g_sessions_filtering.fetch_sub(1);
}

::dz::SysmoduleInfo GetInfo() {
    ::dz::SysmoduleInfo i{};
    i.version = ::dz::VersionPacked;
    i.sessions = g_sessions.load();
    i.filtering = g_sessions_filtering.load();
    i.flags = (g_sd_mounted.load() ? ::dz::InfoSdMounted : 0) | (g_config_ok.load() ? ::dz::InfoConfigOk : 0) | (g_logging.load() ? ::dz::InfoLogging : 0);
    u32 loaded = 0;
    for (int s = 0; s < MaxProfileSlots; s++) if (g_profile[s].id.load() != 0 && g_profile[s].refs.load() > 0 && g_profile[s].loaded.load()) loaded++;
    i.profiles = loaded;
    i.uptime_s = g_start_ns == 0 ? 0 : static_cast<u32>((NowNs() - g_start_ns) / 1000000000LL);
    i.config_reads = g_config_reads.load();
    u64 used = 0, total = 0;
    if (R_SUCCEEDED(svc::GetInfo(std::addressof(used), svc::InfoType_UsedMemorySize, static_cast<svc::Handle>(svc::PseudoHandle::CurrentProcess), 0))) i.mem_used = static_cast<u32>(used);
    if (R_SUCCEEDED(svc::GetInfo(std::addressof(total), svc::InfoType_TotalMemorySize, static_cast<svc::Handle>(svc::PseudoHandle::CurrentProcess), 0))) i.mem_total = static_cast<u32>(total);
    return i;
}

void NotifyPreview() {
    g_preview_last_ns.store(NowNs());
}

int AcquireProfile(uint64_t program_id) {
    if (program_id == 0) return -1;
    std::scoped_lock lk(g_profile_mutex);
    int free_slot = -1;
    for (int i = 0; i < MaxProfileSlots; i++) {
        if (g_profile[i].id.load() == program_id && g_profile[i].refs.load() > 0) {
            g_profile[i].refs.fetch_add(1);
            return i;
        }
        if (free_slot < 0 && g_profile[i].refs.load() == 0) free_slot = i;
    }
    if (free_slot < 0) return -1;
    ProfileSlot &s = g_profile[free_slot];
    s.loaded.store(false);
    s.id.store(program_id);
    s.refs.store(1);
    return free_slot;
}

void ReleaseProfile(int slot) {
    if (slot < 0 || slot >= MaxProfileSlots) return;
    std::scoped_lock lk(g_profile_mutex);
    if (g_profile[slot].refs.fetch_sub(1) <= 1) {
        g_profile[slot].refs.store(0);
        g_profile[slot].loaded.store(false);
        g_profile[slot].id.store(0);
    }
}

Settings GetSettings(int profile) {
    const s64 last = g_preview_last_ns.load();
    Settings s{};
    const bool use_profile = profile >= 0 && profile < MaxProfileSlots && g_profile[profile].loaded.load();
    const AtomicPad *src = use_profile ? g_profile[profile].pad : g_pad;
    for (int i = 0; i < ::dz::PadCount; i++) {
        s.pad[i].left      = src[i].left.load();
        s.pad[i].right     = src[i].right.load();
        s.pad[i].sat_left  = src[i].sat_left.load();
        s.pad[i].sat_right = src[i].sat_right.load();
        s.pad[i].curve_left  = src[i].curve_left.load();
        s.pad[i].curve_right = src[i].curve_right.load();
        s.pad[i].neg_left  = src[i].neg_left.load();
        s.pad[i].neg_right = src[i].neg_right.load();
        s.pad[i].rescale_left  = src[i].rescale_left.load();
        s.pad[i].rescale_right = src[i].rescale_right.load();
        s.pad[i].snap_left  = src[i].snap_left.load();
        s.pad[i].snap_right = src[i].snap_right.load();
    }
    s.passthrough = last != 0 && (NowNs() - last) < PreviewTimeoutMs * 1000000LL;
    return s;
}

bool AnyFilterConfigured(const Settings &s) {
    for (int i = 0; i < ::dz::PadCount; i++) {
        if (PadFilterActive(s.pad[i])) return true;
    }
    return false;
}

void EarlyReadConfig() {
    FsFileSystem sd;
    if (R_FAILED(fsOpenSdCardFileSystem(std::addressof(sd)))) return;
    ON_SCOPE_EXIT { fsFsClose(std::addressof(sd)); };
    FsFile f;
    if (R_FAILED(fsFsOpenFile(std::addressof(sd), "/config/DriftDenialNX/config.ini", FsOpenMode_Read, std::addressof(f)))) return;
    ON_SCOPE_EXIT { fsFileClose(std::addressof(f)); };
    char *const buf = g_cfg_buf;   // (the config thread is not running yet)
    u64 got = 0;
    if (R_FAILED(fsFileRead(std::addressof(f), 0, buf, ::dz::ConfigBufMax - 1, FsReadOption_None, std::addressof(got)))) return;
    ::dz::Config c;
    ::dz::ParseConfig(buf, static_cast<size_t>(got), c);
    g_logging.store(c.logging);
}

}  // namespace ams::dzrt
