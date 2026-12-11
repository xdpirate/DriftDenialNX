// Config format shared by the sysmodule and the NRO app.
// Pure parsing/formatting (no file I/O, no Switch headers) so it can be unit
// tested on a PC. Each side does its own file access.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace dz {

constexpr const char *ConfigDir   = "sdmc:/config/DriftDenialNX";
constexpr const char *ConfigPath  = "sdmc:/config/DriftDenialNX/config.ini";
constexpr const char *ConfigTmp   = "sdmc:/config/DriftDenialNX/config.tmp";
// While the config app is open it rewrites this file ~4x/second. As long as its
// content keeps changing, the sysmodule hands out UNFILTERED input so the app
// can display the true raw stick position (the app itself is also MITM'd).

constexpr int MinPercent = 1;   // smallest active deadzone
constexpr int MaxPercent = 50;  // hard cap: beyond this, replace the stick

// Controllers, in the order of the HID npad array: 0..7 = Player 1..8, 8 = Handheld
// (the Switch Lite's built-in controls, or Joy-Cons attached to a console in handheld mode).
// A pair of Joy-Cons is one controller (one Player slot); so is a Pro Controller.
constexpr int PadCount     = 9;
constexpr int PadHandheld  = 8;
constexpr int PlayerCount  = 8;

struct PadConfig {
    int left  = 0;          // percent; 0 = filter off for this stick
    int right = 0;
};

struct Config {
    PadConfig pad[PadCount];
    bool rescale = true;    // remap [deadzone..max] -> [0..max] (no "jump" at the edge)
    bool logging = false;   // sysmodule writes boot.txt / log.txt (diagnostics only)
};

inline int ClampPercent(int v) {
    return v < 0 ? 0 : (v > MaxPercent ? MaxPercent : v);
}

// Minimal, allocation-free atoi (optional sign, decimal digits, stops at the first other char).
inline int ParseInt(const char *s) {
    while (*s == ' ' || *s == '\t') s++;
    bool neg = false;
    if (*s == '-') { neg = true; s++; } else if (*s == '+') { s++; }
    long v = 0;
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        if (v > 100000) v = 100000;
        s++;
    }
    return static_cast<int>(neg ? -v : v);
}

// Parses "key=value" lines. Unknown keys, comments (; #) and [sections] are ignored.
// Invalid values are clamped. `c` keeps its previous values for keys that are absent.
inline void ParseConfig(const char *text, size_t len, Config &c) {
    size_t pos = 0;
    while (pos < len) {
        size_t end = pos;
        while (end < len && text[end] != '\n') end++;

        char line[96];
        size_t n = end - pos;
        if (n >= sizeof(line)) n = sizeof(line) - 1;
        memcpy(line, text + pos, n);
        line[n] = '\0';
        pos = end + 1;

        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == ';' || *p == '#' || *p == '[' || *p == '\0') continue;

        char *eq = strchr(p, '=');
        if (eq == nullptr) continue;
        *eq = '\0';

        char *kend = eq;
        while (kend > p && (kend[-1] == ' ' || kend[-1] == '\t' || kend[-1] == '\r')) *--kend = '\0';
        const char *val = eq + 1;

        if      (strcmp(p, "rescale") == 0) { c.rescale = (ParseInt(val) != 0); continue; }
        else if (strcmp(p, "logging") == 0) { c.logging = (ParseInt(val) != 0); continue; }

        // "<pad>_left" / "<pad>_right", pad = handheld | p1 .. p8
        const char *us = strchr(p, '_');
        if (us == nullptr) continue;
        int idx = -1;
        const size_t nlen = static_cast<size_t>(us - p);
        if (nlen == 8 && strncmp(p, "handheld", 8) == 0) idx = PadHandheld;
        else if (nlen == 2 && p[0] == 'p' && p[1] >= '1' && p[1] <= '8') idx = p[1] - '1';
        if (idx < 0) continue;
        if      (strcmp(us + 1, "left") == 0)  c.pad[idx].left  = ClampPercent(ParseInt(val));
        else if (strcmp(us + 1, "right") == 0) c.pad[idx].right = ClampPercent(ParseInt(val));
    }
}

inline const char *PadKey(int idx) {
    static const char *const keys[PadCount] = {"p1", "p2", "p3", "p4", "p5", "p6", "p7", "p8", "handheld"};
    return keys[idx < 0 ? 0 : (idx >= PadCount ? PadCount - 1 : idx)];
}

// Returns the number of bytes written (excluding the terminator).
inline size_t FormatConfig(char *buf, size_t cap, const Config &c) {
    size_t n = 0;
    auto add = [&](const char *fmt, auto... args) {
        if (n + 1 >= cap) return;
        const int w = snprintf(buf + n, cap - n, fmt, args...);
        if (w > 0) n += (static_cast<size_t>(w) >= cap - n) ? cap - n - 1 : static_cast<size_t>(w);
    };
    add("; DriftDenialNX configuration\n"
        "; deadzone = percent of full stick travel, 0 = off, max %d\n"
        "; handheld = built-in controls / handheld mode, p1..p8 = controller in player slot 1..8\n"
        "[general]\n"
        "rescale=%d\n"
        "logging=%d\n"
        "[deadzone]\n",
        MaxPercent, c.rescale ? 1 : 0, c.logging ? 1 : 0);
    for (int i = 0; i < PadCount; i++) {
        add("%s_left=%d\n%s_right=%d\n", PadKey(i), ClampPercent(c.pad[i].left), PadKey(i), ClampPercent(c.pad[i].right));
    }
    return n;
}

}  // namespace dz
