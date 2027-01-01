// Per-game profiles: file naming, file format and helpers shared by the sysmodule and the NRO app.
// Pure functions (no file I/O, no Switch headers) so they can be unit tested on a PC.
//
// A profile is sdmc:/config/DriftDenialNX/games/<16 hex digit title id>.ini. It holds ONLY the
// per-controller filter settings (the same keys config.ini uses) plus the game's name, so the app can
// list profiles of games that are no longer installed:
//     [profile]
//     name=Some Game
//     [deadzone]
//     p1_left=...
// A game with a profile uses it INSTEAD of the settings in config.ini (it does not inherit from them).
// Everything else (theme, debug logging, ...) stays in config.ini.
#pragma once

#include "dz_config.hpp"

namespace dz {

constexpr size_t ProfileNameMax = 160;   // including the terminator
constexpr size_t ProfileFileMax = ConfigBufMax; // the sysmodule reads a profile through a buffer this big

// "<GamesDir>/<id>.ini" (lowercase hex, 16 digits).
inline void ProfilePath(char *out, size_t cap, uint64_t title_id) {
    snprintf(out, cap, "%s/%016llx.ini", GamesDir, static_cast<unsigned long long>(title_id));
}

inline void ProfileTmpPath(char *out, size_t cap, uint64_t title_id) {
    snprintf(out, cap, "%s/%016llx.tmp", GamesDir, static_cast<unsigned long long>(title_id));
}

// True if `file` is exactly "<16 hex digits>.ini" (either case); returns the id.
inline bool ParseProfileFileName(const char *file, uint64_t &id) {
    if (strlen(file) != 20 || strcmp(file + 16, ".ini") != 0) return false;
    uint64_t v = 0;
    for (int i = 0; i < 16; i++) {
        const char ch = file[i];
        uint64_t d;
        if      (ch >= '0' && ch <= '9') d = static_cast<uint64_t>(ch - '0');
        else if (ch >= 'a' && ch <= 'f') d = static_cast<uint64_t>(ch - 'a' + 10);
        else if (ch >= 'A' && ch <= 'F') d = static_cast<uint64_t>(ch - 'A' + 10);
        else return false;
        v = (v << 4) | d;
    }
    id = v;
    return true;
}

// Game titles are UTF-8, the app's font is ASCII only. Converts a title into plain ASCII: accented Latin
// letters lose their accents, typographic quotes/dashes become plain ones, (TM)/(R)/(C) signs are dropped
// and every other character becomes a '?'. Control characters and '=' are dropped / replaced so the name
// is always safe to store as "name=..." in an ini file. Leading/trailing blanks are trimmed, runs of blanks
// collapse. An empty result becomes "Unknown game". Returns the number of '?' that were produced.
inline int AsciiName(const char *utf8, char *out, size_t cap, bool unicode = false) {
    if (cap == 0) return 0;
    size_t n = 0;
    int unknown = 0;
    bool pending_space = false;
    auto put = [&](const char *s) {
        if (s[0] == ' ' && s[1] == '\0') { pending_space = true; return; }
        const size_t len = strlen(s);
        if (len == 0) return;
        const size_t need = len + ((pending_space && n > 0) ? 1 : 0);
        if (n + need + 1 > cap) return;   // all or nothing, so a multi-byte character is never cut in half
        if (pending_space && n > 0) out[n++] = ' ';
        pending_space = false;
        memcpy(out + n, s, len);
        n += len;
    };
    const unsigned char *p = reinterpret_cast<const unsigned char *>(utf8);
    while (*p) {
        uint32_t cp = *p;
        int extra = 0;
        if      (cp < 0x80) extra = 0;
        else if ((cp & 0xE0) == 0xC0) { cp &= 0x1F; extra = 1; }
        else if ((cp & 0xF0) == 0xE0) { cp &= 0x0F; extra = 2; }
        else if ((cp & 0xF8) == 0xF0) { cp &= 0x07; extra = 3; }
        else { p++; put("?"); unknown++; continue; }   // stray continuation byte
        p++;
        bool bad = false;
        for (int i = 0; i < extra; i++) {
            if ((*p & 0xC0) != 0x80) { bad = true; break; }
            cp = (cp << 6) | (*p & 0x3F);
            p++;
        }
        if (bad) { put("?"); unknown++; continue; }

        const char *rep = nullptr;
        char one[2] = {0, 0};
        if (cp < 0x20 || cp == 0x7F) rep = "";
        else if (cp == '=') rep = "-";
        else if (cp < 0x7F) { one[0] = static_cast<char>(cp); rep = one; }
        else if (cp == 0xA0 || cp == 0x2002 || cp == 0x2003 || cp == 0x2009 || cp == 0x3000) rep = " ";
        else if (cp == 0xA9 || cp == 0xAE || cp == 0x2122 || cp == 0xB7) rep = "";
        else if (cp == 0x2018 || cp == 0x2019 || cp == 0xB4) rep = "'";
        else if (cp == 0x201C || cp == 0x201D) rep = "\"";
        else if (cp == 0x2013 || cp == 0x2014 || cp == 0x2212) rep = "-";
        else if (cp == 0x2026) rep = "...";
        else if (!unicode && cp >= 0xC0 && cp <= 0xFF && cp != 0xD7 && cp != 0xF7) {
            // Latin-1 letters, indexed from U+00C0.
            static const char *const map[64] = {
                "A","A","A","A","A","A","AE","C","E","E","E","E","I","I","I","I",
                "D","N","O","O","O","O","O",nullptr,"O","U","U","U","U","Y","P","ss",
                "a","a","a","a","a","a","ae","c","e","e","e","e","i","i","i","i",
                "d","n","o","o","o","o","o",nullptr,"o","u","u","u","u","y","p","y"};
            rep = map[cp - 0xC0];
        }
        char enc[5] = {0, 0, 0, 0, 0};
        if (rep == nullptr && unicode && cp >= 0xA0 && cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xF8FF) && (cp & 0xFFFE) != 0xFFFE) {
            // Keep the character as UTF-8 (the app draws it with the console's system font).
            if (cp < 0x800)       { enc[0] = static_cast<char>(0xC0 | (cp >> 6));  enc[1] = static_cast<char>(0x80 | (cp & 0x3F)); }
            else if (cp < 0x10000) { enc[0] = static_cast<char>(0xE0 | (cp >> 12)); enc[1] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); enc[2] = static_cast<char>(0x80 | (cp & 0x3F)); }
            else                  { enc[0] = static_cast<char>(0xF0 | (cp >> 18)); enc[1] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); enc[2] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); enc[3] = static_cast<char>(0x80 | (cp & 0x3F)); }
            rep = enc;
        }
        if (rep == nullptr) { rep = "?"; unknown++; }
        put(rep);
    }
    out[n] = '\0';
    if (n == 0) snprintf(out, cap, "Unknown game");
    return unknown;
}

// Like AsciiName, but characters outside ASCII are kept (as UTF-8) instead of being transliterated or
// replaced; private-use and invalid characters still become '?'. This is the name that is stored and shown.
inline int CleanName(const char *utf8, char *out, size_t cap) { return AsciiName(utf8, out, cap, true); }

// Writes a profile file: the name plus the per-controller settings of `c` (theme/logging are not written).
// Returns the number of bytes written (excluding the terminator).
inline size_t FormatProfile(char *buf, size_t cap, const Config &c, const char *name) {
    if (cap == 0) return 0;
    char safe[ProfileNameMax];
    CleanName(name ? name : "", safe, sizeof safe);
    size_t n = 0;
    const int w = snprintf(buf, cap,
        "; DriftDenialNX game profile (replaces the settings in config.ini for this game)\n"
        "; Same keys as config.ini. Only the per-controller settings live here.\n"
        "[profile]\n"
        "name=%s\n"
        "[deadzone]\n", safe);
    if (w > 0) n = (static_cast<size_t>(w) >= cap) ? cap - 1 : static_cast<size_t>(w);
    n += FormatPadKeys(buf + n, n < cap ? cap - n : 0, c);
    return n;
}

// Reads "name=" from a profile file into `out` (always terminated; empty string if there is none).
inline void ParseProfileName(const char *text, size_t len, char *out, size_t cap) {
    if (cap == 0) return;
    out[0] = '\0';
    size_t pos = 0;
    while (pos < len) {
        size_t end = pos;
        while (end < len && text[end] != '\n') end++;
        size_t n = end - pos;
        const char *line = text + pos;
        pos = end + 1;
        while (n > 0 && (*line == ' ' || *line == '\t')) { line++; n--; }
        while (n > 0 && (line[n - 1] == '\r' || line[n - 1] == ' ' || line[n - 1] == '\t')) n--;
        if (n >= 5 && strncmp(line, "name=", 5) == 0) {
            n -= 5;
            if (n >= cap) n = cap - 1;
            memcpy(out, line + 5, n);
            out[n] = '\0';
            char tmp[ProfileNameMax];
            CleanName(out, tmp, sizeof tmp);
            snprintf(out, cap, "%s", tmp);
            return;
        }
    }
}

// True if every per-controller setting of the two configs is the same (theme/logging are ignored).
inline bool SamePads(const Config &a, const Config &b) {
    for (int i = 0; i < PadCount; i++) {
        const PadConfig &p = a.pad[i], &q = b.pad[i];
        if (p.left != q.left || p.right != q.right || p.sat_left != q.sat_left || p.sat_right != q.sat_right ||
            p.neg_left != q.neg_left || p.neg_right != q.neg_right || p.curve_left != q.curve_left || p.curve_right != q.curve_right ||
            p.rescale_left != q.rescale_left || p.rescale_right != q.rescale_right || p.snap_left != q.snap_left || p.snap_right != q.snap_right) return false;
    }
    return true;
}

// Case-insensitive title order for the game list; ties are broken by title id so the order is stable.
// Accented letters sort as their plain letters; titles in other scripts sort after the Latin ones.
inline int CompareTitles(const char *name_a, uint64_t ida, const char *name_b, uint64_t idb) {
    char ka[ProfileNameMax], kb[ProfileNameMax];
    AsciiName(name_a, ka, sizeof ka);
    AsciiName(name_b, kb, sizeof kb);
    for (char *k = ka; *k; k++) if (*k == '?') *k = '~';
    for (char *k = kb; *k; k++) if (*k == '?') *k = '~';
    const char *a = ka, *b = kb;
    for (;; a++, b++) {
        int ca = static_cast<unsigned char>(*a), cb = static_cast<unsigned char>(*b);
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return ca < cb ? -1 : 1;
        if (ca == 0) break;
    }
    return ida < idb ? -1 : (ida > idb ? 1 : 0);
}

}  // namespace dz
