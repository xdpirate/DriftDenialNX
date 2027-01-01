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
// Per-game profiles: one file per game, named after its 16 digit title id (see dz_profile.hpp).
constexpr const char *GamesDir    = "sdmc:/config/DriftDenialNX/games";
// While the config app is open it rewrites this file ~4x/second. As long as its
// content keeps changing, the sysmodule hands out UNFILTERED input so the app
// can display the true raw stick position (the app itself is also MITM'd).

constexpr int MinPercent = 1;   // smallest active deadzone
constexpr int MaxPercent = 50;  // hard cap: beyond this, replace the stick
constexpr int MaxSaturation = 100;  // saturation point: 100 = off (default), 0 = any movement is full deflection
constexpr int MaxCurve = 100;       // response curve: -100..+100, 0 = straight line (off, default)
constexpr int MaxNegative = 90;     // negative deadzone: 0 = off (default); the smallest output a moved stick produces, in % of travel

// Controllers, in the order of the HID npad array: 0..7 = Player 1..8, 8 = Handheld
// (the Switch Lite's built-in controls, or Joy-Cons attached to a console in handheld mode).
// A pair of Joy-Cons is one controller (one Player slot); so is a Pro Controller.
constexpr int PadCount     = 9;
constexpr int PadHandheld  = 8;
constexpr int PlayerCount  = 8;

struct PadConfig {
    int left  = 0;          // percent; 0 = filter off for this stick
    int right = 0;
    int sat_left  = MaxSaturation;   // percent of travel at which the stick reads full (after the deadzone); 100 = off
    int sat_right = MaxSaturation;
    int neg_left  = 0;      // negative deadzone (percent of travel); 0 = off
    int neg_right = 0;
    int curve_left  = 0;    // response curve (-100..+100 percent); 0 = off
    int curve_right = 0;
    bool rescale_left  = true;   // smooth edge: remap [deadzone..max] -> [0..max] (no "jump" at the edge); per stick
    bool rescale_right = true;
    int snap_left  = 0;     // axis snap: 0 = none, 1 = principal (8-way), 2 = cardinal (4-way), 3 = intercardinal (4-way diagonal)
    int snap_right = 0;
};

constexpr int SnapModeMax = 3;
// Size of the buffers the sysmodule and the app read config.ini / profile files through. The files are about 3.3 KB
// today; this leaves room to grow.
constexpr size_t ConfigBufMax = 8192;

// ---- Theme (used by the app only; the sysmodule just parses and ignores it) ----------------------
// Colors are 0xRRGGBB. The [theme] section is written LAST in the file: the sysmodule only reads the
// first 4 KB of config.ini, so if the file ever outgrows that, only theme data is cut off.
enum ThemeMode { ThemeDark = 0, ThemeLight = 1, ThemeCustom = 2, ThemeModeCount = 3 };

enum ThemeColor {
    ColorBg, ColorPanel, ColorText, ColorDim, ColorAccent, ColorDead, ColorGood, ColorWarn, ColorSel, ColorField,
    ThemeColorCount
};

// Config keys (color_<name>) and the labels the app shows, in ThemeColor order.
constexpr const char *ThemeColorKey[ThemeColorCount] = {
    "bg", "panel", "text", "dim", "accent", "dead", "good", "warn", "sel", "field"};
constexpr const char *ThemeColorLabel[ThemeColorCount] = {
    "Background", "Panel", "Text", "Dim text", "Accent / highlight", "Dead zone", "Good", "Warning", "Selected row", "Stick field / bars"};

constexpr uint32_t DarkTheme[ThemeColorCount] = {
    0x16181E, 0x20232C, 0xE8EAEF, 0x8A909E, 0x2FB5F0, 0xE54B4B, 0x4CCB7A, 0xF0B43A, 0x2B3344, 0x12141A};
constexpr uint32_t LightTheme[ThemeColorCount] = {
    0xFFFFFF, 0xEDF0F6, 0x000000, 0x5A6272, 0x14308C, 0xC62828, 0x1B7A3E, 0xA85F00, 0xD3DDF3, 0xDDE3EE};

struct Config {
    PadConfig pad[PadCount];
    bool logging = false;   // sysmodule writes boot.txt / log.txt (diagnostics only)
    int  theme = ThemeDark; // ThemeMode
    bool variable_font = false; // app only: false = monospace (default), true = variable-width
    uint32_t custom[ThemeColorCount] = {
        DarkTheme[0], DarkTheme[1], DarkTheme[2], DarkTheme[3], DarkTheme[4],
        DarkTheme[5], DarkTheme[6], DarkTheme[7], DarkTheme[8], DarkTheme[9]};
};

inline const char *ThemeName(int mode) {
    return mode == ThemeLight ? "light" : (mode == ThemeCustom ? "custom" : "dark");
}

inline int ClampPercent(int v) {
    return v < 0 ? 0 : (v > MaxPercent ? MaxPercent : v);
}

inline int ClampSaturation(int v) {
    return v < 0 ? 0 : (v > MaxSaturation ? MaxSaturation : v);
}

inline int ClampCurve(int v) {
    return v < -MaxCurve ? -MaxCurve : (v > MaxCurve ? MaxCurve : v);
}

inline int ClampSnap(int v) {
    return v < 0 ? 0 : (v > SnapModeMax ? SnapModeMax : v);
}

inline int ClampNegative(int v) {
    return v < 0 ? 0 : (v > MaxNegative ? MaxNegative : v);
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

// "rrggbb" or "rgb", optional leading '#', surrounding blanks allowed. Returns false (and leaves
// `out` alone) for anything else.
inline bool ParseHexColor(const char *s, uint32_t &out) {
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '#') s++;
    uint32_t v = 0;
    int n = 0;
    for (; n < 7; n++) {
        const char ch = s[n];
        uint32_t d;
        if      (ch >= '0' && ch <= '9') d = static_cast<uint32_t>(ch - '0');
        else if (ch >= 'a' && ch <= 'f') d = static_cast<uint32_t>(ch - 'a' + 10);
        else if (ch >= 'A' && ch <= 'F') d = static_cast<uint32_t>(ch - 'A' + 10);
        else break;
        v = (v << 4) | d;
    }
    const char *e = s + n;
    while (*e == ' ' || *e == '\t' || *e == '\r') e++;
    if (*e != '\0') return false;
    if (n == 6) { out = v; return true; }
    if (n == 3) {
        const uint32_t r = (v >> 8) & 0xF, g = (v >> 4) & 0xF, b = v & 0xF;
        out = (r * 0x11) << 16 | (g * 0x11) << 8 | (b * 0x11);
        return true;
    }
    return false;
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

        // Older files: v1.2.0 has one global "rescale" and v1.2.1 one "<pad>_rescale" per controller. Both are
        // applied to the sticks they cover; "<pad>_rescale_left/right" (written now) override them.
        if      (strcmp(p, "rescale") == 0) { const bool r = (ParseInt(val) != 0); for (int i = 0; i < PadCount; i++) c.pad[i].rescale_left = c.pad[i].rescale_right = r; continue; }
        else if (strcmp(p, "logging") == 0) { c.logging = (ParseInt(val) != 0); continue; }
        else if (strcmp(p, "theme") == 0) {
            while (*val == ' ' || *val == '\t') val++;
            char name[8] = {};
            for (size_t k = 0; k + 1 < sizeof(name) && val[k] != '\0' && val[k] != ' ' && val[k] != '\t' && val[k] != '\r'; k++) {
                name[k] = (val[k] >= 'A' && val[k] <= 'Z') ? static_cast<char>(val[k] + 32) : val[k];
            }
            if      (strcmp(name, "dark") == 0)   c.theme = ThemeDark;
            else if (strcmp(name, "light") == 0)  c.theme = ThemeLight;
            else if (strcmp(name, "custom") == 0) c.theme = ThemeCustom;
            continue;
        }
        else if (strcmp(p, "font") == 0) {
            while (*val == ' ' || *val == '\t') val++;
            c.variable_font = (val[0] == 'v' || val[0] == 'V');   // "variable" (anything else: monospace)
            continue;
        }
        else if (strncmp(p, "color_", 6) == 0) {
            for (int k = 0; k < ThemeColorCount; k++) {
                if (strcmp(p + 6, ThemeColorKey[k]) == 0) {
                    uint32_t v;
                    if (ParseHexColor(val, v)) c.custom[k] = v;  // invalid text keeps the previous color
                    break;
                }
            }
            continue;
        }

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
        else if (strcmp(us + 1, "saturation_left") == 0)  c.pad[idx].sat_left  = ClampSaturation(ParseInt(val));
        else if (strcmp(us + 1, "saturation_right") == 0) c.pad[idx].sat_right = ClampSaturation(ParseInt(val));
        else if (strcmp(us + 1, "negative_left") == 0)    c.pad[idx].neg_left  = ClampNegative(ParseInt(val));
        else if (strcmp(us + 1, "negative_right") == 0)   c.pad[idx].neg_right = ClampNegative(ParseInt(val));
        else if (strcmp(us + 1, "curve_left") == 0)       c.pad[idx].curve_left  = ClampCurve(ParseInt(val));
        else if (strcmp(us + 1, "curve_right") == 0)      c.pad[idx].curve_right = ClampCurve(ParseInt(val));
        else if (strcmp(us + 1, "rescale") == 0)          c.pad[idx].rescale_left = c.pad[idx].rescale_right = (ParseInt(val) != 0);
        else if (strcmp(us + 1, "rescale_left") == 0)     c.pad[idx].rescale_left  = (ParseInt(val) != 0);
        else if (strcmp(us + 1, "rescale_right") == 0)    c.pad[idx].rescale_right = (ParseInt(val) != 0);
        else if (strcmp(us + 1, "snap_left") == 0)        c.pad[idx].snap_left  = ClampSnap(ParseInt(val));
        else if (strcmp(us + 1, "snap_right") == 0)       c.pad[idx].snap_right = ClampSnap(ParseInt(val));
    }
}

inline const char *PadKey(int idx) {
    static const char *const keys[PadCount] = {"p1", "p2", "p3", "p4", "p5", "p6", "p7", "p8", "handheld"};
    return keys[idx < 0 ? 0 : (idx >= PadCount ? PadCount - 1 : idx)];
}

// The per-controller keys (every filter setting of all 9 slots), shared by config.ini and game profiles.
// Returns the number of bytes written (excluding the terminator); cap == 0 writes nothing.
inline size_t FormatPadKeys(char *buf, size_t cap, const Config &c) {
    size_t n = 0;
    if (cap == 0) return 0;
    buf[0] = '\0';
    auto add = [&](const char *fmt, auto... args) {
        if (n + 1 >= cap) return;
        const int w = snprintf(buf + n, cap - n, fmt, args...);
        if (w > 0) n += (static_cast<size_t>(w) >= cap - n) ? cap - n - 1 : static_cast<size_t>(w);
    };
    for (int i = 0; i < PadCount; i++) {
        add("%s_left=%d\n%s_right=%d\n%s_saturation_left=%d\n%s_saturation_right=%d\n", PadKey(i), ClampPercent(c.pad[i].left), PadKey(i), ClampPercent(c.pad[i].right),
            PadKey(i), ClampSaturation(c.pad[i].sat_left), PadKey(i), ClampSaturation(c.pad[i].sat_right));
        add("%s_curve_left=%d\n%s_curve_right=%d\n", PadKey(i), ClampCurve(c.pad[i].curve_left), PadKey(i), ClampCurve(c.pad[i].curve_right));
        add("%s_negative_left=%d\n%s_negative_right=%d\n%s_rescale_left=%d\n%s_rescale_right=%d\n", PadKey(i), ClampNegative(c.pad[i].neg_left), PadKey(i), ClampNegative(c.pad[i].neg_right),
            PadKey(i), c.pad[i].rescale_left ? 1 : 0, PadKey(i), c.pad[i].rescale_right ? 1 : 0);
        add("%s_snap_left=%d\n%s_snap_right=%d\n", PadKey(i), ClampSnap(c.pad[i].snap_left), PadKey(i), ClampSnap(c.pad[i].snap_right));
    }
    return n;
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
        "; saturation_left/right = percent of travel (after the deadzone) at which that stick reads full, 100 = off\n"
        "; negative_left/right = smallest output (percent of travel) once the stick moves, 0 = off, max %d\n"
        "; curve_left/right = response curve, -%d..%d (positive = softer around the centre, negative = more sensitive), 0 = off\n"
        "; rescale_left/right = smooth edge (1 = on)\n"
        "; snap_left/right = axis snap, 0 = none, 1 = principal (8-way), 2 = cardinal (4-way), 3 = intercardinal (4-way diagonal)\n"
        "; handheld = built-in controls / handheld mode, p1..p8 = controller in player slot 1..8\n"
        "[general]\n"
        "logging=%d\n"
        "[deadzone]\n",
        MaxPercent, MaxNegative, MaxCurve, MaxCurve, c.logging ? 1 : 0);
    n += FormatPadKeys(buf + n, n < cap ? cap - n : 0, c);
    // Keep this section last (see the note above ThemeMode).
    add("[theme]\n; theme = dark | light | custom;  color_* = html colors (rrggbb), used by the custom theme\ntheme=%s\n; font = monospace | variable\nfont=%s\n", ThemeName(c.theme), c.variable_font ? "variable" : "monospace");
    for (int k = 0; k < ThemeColorCount; k++) add("color_%s=%06x\n", ThemeColorKey[k], static_cast<unsigned>(c.custom[k] & 0xFFFFFF));
    return n;
}

}  // namespace dz
