// DriftDenialNX configuration app (NRO). Draws straight into the libnx framebuffer
// (software rendering, built-in bitmap font): no dependencies beyond libnx.
//
// Controls
//   Up / Down      select row
//   Left / Right   change value by 1   (L / R: by 5); on the Controller row: previous / next controller
//   A              press the selected action / toggle
//   Y              reset deadzones and saturation (keeps logging and theme)
//   X              save to SD card
//   ZL             open / close the diagnostics page (raw sticks, connected controllers, modules)
//   ZR             open / close the options page (sysmodule start, start at boot, logging, theme)
//   -              toggle the stick previews between live input and "what the game sees"
//   +              quit (asks if there are unsaved changes)
#include <switch.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>

#include "../../common/dz_config.hpp"
#include "../../common/dz_filter.hpp"
#include "../../common/dz_calibrate.hpp"
#include "font_data.h"
#include "logo_data.h"
#include "qr_data.h"

namespace {

constexpr int ScreenW = 1280, ScreenH = 720;
constexpr const char *AppVersion = "v1.4.0";   // shown in the header and the About box; keep in sync with APP_VERSION in app/Makefile

enum Row { RowPad, RowCalibrate, RowLeft, RowRight, RowSatLeft, RowSatRight, RowNegLeft, RowNegRight, RowCurveLeft, RowCurveRight, RowRescaleLeft, RowRescaleRight, RowCopyAll, RowCount };
enum OptRow { OptBoot, OptLogging, OptTheme, OptReboot, OptAbout, OptRowCount };
enum Page { PageMain, PageDiag, PageOptions };

constexpr uint32_t Rgb(uint32_t r, uint32_t g, uint32_t b) { return r | (g << 8) | (b << 16) | 0xFF000000u; }

// The UI colors are runtime values: SetPalette() loads one of the dz::*Theme tables (0xRRGGBB).
uint32_t ColBg, ColPanel, ColText, ColDim, ColAccent, ColDead, ColGood, ColWarn, ColSel, ColField;

constexpr uint32_t FromHex(uint32_t v) { return Rgb((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF); }

void SetPalette(const uint32_t *p) {
    ColBg     = FromHex(p[dz::ColorBg]);
    ColPanel  = FromHex(p[dz::ColorPanel]);
    ColText   = FromHex(p[dz::ColorText]);
    ColDim    = FromHex(p[dz::ColorDim]);
    ColAccent = FromHex(p[dz::ColorAccent]);
    ColDead   = FromHex(p[dz::ColorDead]);
    ColGood   = FromHex(p[dz::ColorGood]);
    ColWarn   = FromHex(p[dz::ColorWarn]);
    ColSel    = FromHex(p[dz::ColorSel]);
    ColField  = FromHex(p[dz::ColorField]);
}

const uint32_t *PaletteFor(const dz::Config &c) {
    return c.theme == dz::ThemeLight ? dz::LightTheme : (c.theme == dz::ThemeCustom ? c.custom : dz::DarkTheme);
}

u32 *g_px = nullptr;
u32  g_stride = 0;  // in pixels

inline void Blend(int x, int y, uint32_t col, int a) {
    if (x < 0 || y < 0 || x >= ScreenW || y >= ScreenH || a <= 0) return;
    u32 &d = g_px[y * g_stride + x];
    if (a >= 255) { d = col; return; }
    const int inv = 255 - a;
    const uint32_t r = ((col & 0xFF) * a + (d & 0xFF) * inv) / 255;
    const uint32_t g = (((col >> 8) & 0xFF) * a + ((d >> 8) & 0xFF) * inv) / 255;
    const uint32_t b = (((col >> 16) & 0xFF) * a + ((d >> 16) & 0xFF) * inv) / 255;
    d = Rgb(r, g, b);
}

void FillRect(int x, int y, int w, int h, uint32_t col, int a = 255) {
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) Blend(i, j, col, a);
}

// Anti-aliased disc (inner<=0) or ring.
void Circle(float cx, float cy, float r, float thickness, uint32_t col, int alpha = 255) {
    const int x0 = (int)(cx - r - 2), x1 = (int)(cx + r + 2), y0 = (int)(cy - r - 2), y1 = (int)(cy + r + 2);
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            const float d = std::sqrt((x + 0.5f - cx) * (x + 0.5f - cx) + (y + 0.5f - cy) * (y + 0.5f - cy));
            float cover;
            if (thickness <= 0) {
                cover = r - d + 0.5f;
            } else {
                const float e = std::fabs(d - (r - thickness * 0.5f)) - thickness * 0.5f;
                cover = 0.5f - e;
            }
            if (cover <= 0) continue;
            if (cover > 1) cover = 1;
            Blend(x, y, col, (int)(cover * alpha));
        }
    }
}

int TextWidth(const char *s, int scale = 1) { return (int)std::strlen(s) * FontW * scale; }

// scale 1 uses the normal font; scale 2 uses a font that was rendered at double size (smooth, not enlarged
// pixels). Larger scales (not used so far) enlarge the double size font by whole pixels.
void Text(int x, int y, const char *s, uint32_t col, int scale = 1) {
    const bool large = scale >= 2;
    const int cw = large ? FontLargeW : FontW, ch = large ? FontLargeH : FontH;
    const int k = large ? scale / 2 : 1;   // extra whole-pixel enlargement on top of the chosen font
    for (; *s; s++, x += FontW * scale) {
        const unsigned c = (unsigned char)*s;
        if (c < 32 || c > 126) continue;
        const uint8_t *g = large ? FontLargeData[c - 32] : FontData[c - 32];
        for (int j = 0; j < ch; j++)
            for (int i = 0; i < cw; i++) {
                const int a = g[j * cw + i];
                if (!a) continue;
                for (int sy = 0; sy < k; sy++)
                    for (int sx = 0; sx < k; sx++) Blend(x + i * k + sx, y + j * k + sy, col, a);
            }
    }
}

void TextCentered(int cx, int y, const char *s, uint32_t col, int scale = 1) {
    Text(cx - TextWidth(s, scale) / 2, y, s, col, scale);
}

bool LoadFromSd(dz::Config &c) {
    FILE *f = fopen(dz::ConfigPath, "r");
    if (!f) return false;
    char buf[4096];
    const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';
    dz::ParseConfig(buf, n, c);
    return true;
}

bool SaveToSd(const dz::Config &c) {
    mkdir("sdmc:/config", 0777);
    mkdir(dz::ConfigDir, 0777);

    char buf[4096];
    const size_t n = dz::FormatConfig(buf, sizeof(buf), c);

    // Write a temp file and rename, so the sysmodule never reads a half-written config.
    FILE *f = fopen(dz::ConfigTmp, "w");
    if (!f) return false;
    const bool wrote = (fwrite(buf, 1, n, f) == n) && (fflush(f) == 0);
    fclose(f);
    if (!wrote) return false;

    remove(dz::ConfigPath);  // FAT rename() does not overwrite
    return rename(dz::ConfigTmp, dz::ConfigPath) == 0;
}

// Connection to the sysmodule's tiny "dz:cfg" service. A ping tells it the app is open so it
// hands out raw stick values; everything stays in memory (no SD card writes).
Service g_dz;
bool    g_dz_connected = false;

void PingSysmodule(bool module_running) {
    if (!module_running) {
        if (g_dz_connected) { serviceClose(&g_dz); g_dz_connected = false; }
        return;
    }
    if (!g_dz_connected) {
        if (R_FAILED(smGetService(&g_dz, "dz:cfg"))) return;
        g_dz_connected = true;
    }
    if (R_FAILED(serviceDispatch(&g_dz, 0))) {  // 0 = PreviewPing; failure: connection went away
        serviceClose(&g_dz);
        g_dz_connected = false;
    }
}

bool SameConfig(const dz::Config &a, const dz::Config &b) {
    if (a.logging != b.logging || a.theme != b.theme) return false;
    for (int k = 0; k < dz::ThemeColorCount; k++) {
        if (a.custom[k] != b.custom[k]) return false;
    }
    for (int i = 0; i < dz::PadCount; i++) {
        const dz::PadConfig &p = a.pad[i], &q = b.pad[i];
        if (p.left != q.left || p.right != q.right || p.sat_left != q.sat_left || p.sat_right != q.sat_right ||
            p.neg_left != q.neg_left || p.neg_right != q.neg_right || p.curve_left != q.curve_left || p.curve_right != q.curve_right || p.rescale_left != q.rescale_left || p.rescale_right != q.rescale_right) return false;
    }
    return true;
}

struct StickView { int32_t x, y; };

// preview = false: the live stick as the hardware reports it. preview = true: what games will see with the
// chosen deadzone / smooth edge / saturation point / response curve / negative deadzone (the "games see" label always judges the raw stick).
void DrawStickPanel(int px, int py, int pw, const char *title, StickView raw, int percent, int saturation, int curve, int negative, bool rescale, bool preview, uint32_t accent) {
    StickView s = raw;
    if (preview) dz::FilterStick(s.x, s.y, percent, rescale, saturation, curve, negative);
    FillRect(px, py, pw, 330, ColPanel);
    TextCentered(px + pw / 2, py + 10, title, preview ? ColWarn : ColGood, 1);   // live = green, preview = orange

    const float cx = px + pw / 2.0f, cy = py + 160.0f, R = 110.0f;
    Circle(cx, cy, R, 0, ColField);
    if (percent > 0) Circle(cx, cy, R * percent / 100.0f, 0, ColDead, 90);
    Circle(cx, cy, R, 2, ColDim);
    if (percent > 0) Circle(cx, cy, R * percent / 100.0f, 2, ColDead);
    if (saturation < dz::MaxSaturation) {
        // Where the filtered stick reaches full deflection: with "smooth edge" the saturation point is
        // measured in the travel left after the deadzone, without it in raw travel.
        const float d = percent / 100.0f, sp = saturation / 100.0f;
        const float rr = rescale ? d + sp * (1.0f - d) : sp;
        Circle(cx, cy, R * rr, 2, ColGood);
    }
    if (negative > 0) {
        // Negative deadzone: the smallest output a moved stick produces (a fixed blue, whatever the theme).
        Circle(cx, cy, R * negative / 100.0f, 2, Rgb(70, 130, 255));
    }
    FillRect((int)cx - (int)R, (int)cy, (int)(2 * R), 1, ColDim, 70);
    FillRect((int)cx, (int)cy - (int)R, 1, (int)(2 * R), ColDim, 70);

    float fx = s.x / dz::StickMax, fy = s.y / dz::StickMax;
    const float m = std::sqrt(fx * fx + fy * fy);
    if (m > 1.0f) { fx /= m; fy /= m; }
    Circle(cx + fx * R, cy - fy * R, 7, 0, accent);

    if (curve != 0) {
        // Response curve graph, left of the stick circle: push (x) -> output (y). The dotted diagonal is the
        // untouched straight line; the curve includes the negative deadzone if one is set. The dot shows
        // where the stick is right now (after the deadzone and saturation point, which feed the curve).
        const int gw = 130, gx = px + 25, gy = (int)cy - 60;
        FillRect(gx - 1, gy - 1, gw + 2, gw + 2, ColField);
        FillRect(gx - 1, gy - 1, gw + 2, 1, ColDim, 120);
        FillRect(gx - 1, gy + gw, gw + 2, 1, ColDim, 120);
        FillRect(gx - 1, gy - 1, 1, gw + 2, ColDim, 120);
        FillRect(gx + gw, gy - 1, 1, gw + 2, ColDim, 120);
        for (int i = 0; i < gw; i += 4) FillRect(gx + i, gy + gw - 1 - i, 2, 2, ColDim, 140);   // straight line
        const float nf = negative / 100.0f;
        auto Out = [&](float m) { return m <= 0.0f ? 0.0f : nf + (1.0f - nf) * dz::CurveOut(m, curve); };
        int prev_y = gy + gw - 1;
        for (int i = 0; i < gw; i++) {
            const float o = Out((float)i / (gw - 1));
            const int yy = gy + gw - 1 - (int)std::lround(o * (gw - 1));
            const int y0 = yy < prev_y ? yy : prev_y, y1 = yy < prev_y ? prev_y : yy;
            FillRect(gx + i, y0 - 1, 1, y1 - y0 + 3, accent);
            prev_y = yy;
        }
        StickView t = raw;
        dz::ApplyDeadzone(t.x, t.y, percent, rescale);
        dz::ApplySaturation(t.x, t.y, saturation);
        float tm = std::sqrt((float)t.x * t.x + (float)t.y * t.y) / dz::StickMax;
        if (tm > 1.0f) tm = 1.0f;
        if (tm > 0.0f) Circle(gx + tm * (gw - 1), gy + gw - 1 - Out(tm) * (gw - 1), 5, 0, ColWarn);
        TextCentered(gx + gw / 2, gy + gw + 10, "response curve", ColDim);
    }

    const double mag = std::sqrt((double)s.x * s.x + (double)s.y * s.y);
    const double raw_mag = std::sqrt((double)raw.x * raw.x + (double)raw.y * raw.y);
    char buf[96];
    snprintf(buf, sizeof buf, "x %6d   y %6d   |%d%%|", (int)s.x, (int)s.y, (int)std::lround(mag / dz::StickMax * 100.0));
    TextCentered((int)cx, py + 282, buf, ColDim);

    const bool dead = percent > 0 && raw_mag <= dz::StickMax * percent / 100.0;
    TextCentered((int)cx, py + 303, percent == 0 ? "filter off" : (dead ? "games see: CENTERED" : "games see: active"),
                 percent == 0 ? ColDim : (dead ? ColGood : ColWarn));
}

constexpr u64 ModuleProgramId = 0x00FF000044444E58ULL;

// ---- Controllers ---------------------------------------------------------------------------
// The selector lists the built-in / handheld controls first, then Player 1..8.
// cfg index (dz::Config::pad[]) 8 = handheld, 0..7 = Player 1..8.
constexpr int SelectorCount = dz::PadCount;
int PadIndexForSelector(int s) { return s == 0 ? dz::PadHandheld : s - 1; }

HidNpadIdType NpadIdFor(int pad_idx) {
    return pad_idx == dz::PadHandheld ? HidNpadIdType_Handheld
                                      : static_cast<HidNpadIdType>(HidNpadIdType_No1 + pad_idx);
}

// Human-readable description of what is connected to a controller slot.
const char *StyleName(int pad_idx) {
    const u32 st = hidGetNpadStyleSet(NpadIdFor(pad_idx));
    if (st & HidNpadStyleTag_NpadHandheld) return "built-in / handheld";
    if (st & HidNpadStyleTag_NpadFullKey)  return "Pro Controller";
    if (st & HidNpadStyleTag_NpadJoyDual)  return "Joy-Con pair";
    if (st & HidNpadStyleTag_NpadJoyLeft)  return "Joy-Con (L)";
    if (st & HidNpadStyleTag_NpadJoyRight) return "Joy-Con (R)";
    if (st & (HidNpadStyleTag_NpadSystem | HidNpadStyleTag_NpadSystemExt)) return "other controller";
    return "not connected";
}

bool IsConnected(int pad_idx) { return hidGetNpadStyleSet(NpadIdFor(pad_idx)) != 0; }

void PadTitle(char *out, size_t cap, int pad_idx) {
    if (pad_idx == dz::PadHandheld) snprintf(out, cap, "Built-in controls / handheld mode");
    else snprintf(out, cap, "Player %d  -  %s", pad_idx + 1, StyleName(pad_idx));
}

// Reads the raw stick positions of one controller slot, whatever its style is.
bool ReadSticks(int pad_idx, StickView &l, StickView &r) {
    const HidNpadIdType id = NpadIdFor(pad_idx);
    const u32 st = hidGetNpadStyleSet(id);
    if (st == 0) return false;
    HidNpadHandheldState h; HidNpadFullKeyState f; HidNpadJoyDualState d; HidNpadJoyLeftState jl; HidNpadJoyRightState jr;
    if ((st & HidNpadStyleTag_NpadHandheld) && hidGetNpadStatesHandheld(id, &h, 1) > 0) { l = {h.analog_stick_l.x, h.analog_stick_l.y}; r = {h.analog_stick_r.x, h.analog_stick_r.y}; return true; }
    if ((st & HidNpadStyleTag_NpadFullKey)  && hidGetNpadStatesFullKey(id, &f, 1) > 0)  { l = {f.analog_stick_l.x, f.analog_stick_l.y}; r = {f.analog_stick_r.x, f.analog_stick_r.y}; return true; }
    if ((st & HidNpadStyleTag_NpadJoyDual)  && hidGetNpadStatesJoyDual(id, &d, 1) > 0)  { l = {d.analog_stick_l.x, d.analog_stick_l.y}; r = {d.analog_stick_r.x, d.analog_stick_r.y}; return true; }
    if ((st & HidNpadStyleTag_NpadJoyLeft)  && hidGetNpadStatesJoyLeft(id, &jl, 1) > 0) { l = {jl.analog_stick_l.x, jl.analog_stick_l.y}; r = {jl.analog_stick_r.x, jl.analog_stick_r.y}; return true; }
    if ((st & HidNpadStyleTag_NpadJoyRight) && hidGetNpadStatesJoyRight(id, &jr, 1) > 0){ l = {jr.analog_stick_l.x, jr.analog_stick_l.y}; r = {jr.analog_stick_r.x, jr.analog_stick_r.y}; return true; }
    return false;
}

// ---- Sysmodule control -----------------------------------------------------------------------
bool g_module_running = false;
bool g_module_state_unknown = false;
u64  g_module_pid = 0;

// ---- Start at boot -----------------------------------------------------------------------------
// Atmosphere starts the module at boot only if flags/boot2.flag exists; renaming it to boot2.flag.off
// switches that off (and back on) without deleting anything.
enum BootState { BootEnabled, BootDisabled, BootMissing };
constexpr const char *BootFlagOn  = "sdmc:/atmosphere/contents/00FF000044444E58/flags/boot2.flag";
constexpr const char *BootFlagOff = "sdmc:/atmosphere/contents/00FF000044444E58/flags/boot2.flag.off";

BootState GetBootState() {
    struct stat st;
    if (stat(BootFlagOn, &st) == 0)  return BootEnabled;
    if (stat(BootFlagOff, &st) == 0) return BootDisabled;
    return BootMissing;
}

bool SetBootEnabled(bool enable) {
    return enable ? rename(BootFlagOff, BootFlagOn) == 0 : rename(BootFlagOn, BootFlagOff) == 0;
}

// The Options page edits g_boot_wanted; the flag file is only renamed when the user saves (X).
BootState g_boot_on_disk = BootMissing;
bool      g_boot_wanted  = false;
bool BootPending() { return g_boot_on_disk != BootMissing && g_boot_wanted != (g_boot_on_disk == BootEnabled); }

// Reboots the console (spsm first, bpc as a fallback). Only returns if both failed.
bool RebootConsole() {
    if (R_SUCCEEDED(spsmInitialize())) {
        spsmShutdown(true);
        spsmExit();
    }
    if (R_SUCCEEDED(bpcInitialize())) {
        bpcRebootSystem();
        bpcExit();
    }
    return false;
}

// ---- Scrollable option lists -------------------------------------------------------------------
// A list shows `visible` rows starting at row `top`. The selected row is always scrolled into view and a
// scroll bar appears on the right edge only when there are more rows than fit.
constexpr int MainRowsTop = 402, MainRowPitch = 36, MainRowsVisible = 7;     // main page (below the stick previews)
constexpr int OptRowsTop  = 80,  OptRowPitch  = 40, OptRowsVisible  = 14;    // options page (down to the status line)

int ScrollFollow(int top, int sel, int count, int visible) {
    if (sel < top) top = sel;
    if (sel >= top + visible) top = sel - visible + 1;
    const int max_top = count > visible ? count - visible : 0;
    return top < 0 ? 0 : (top > max_top ? max_top : top);
}

// Y position of row `i` in the list, or -1 when it is scrolled out of view (DrawRow skips those).
int RowY(int i, int top, int y0, int pitch, int visible) {
    return (i >= top && i < top + visible) ? y0 + (i - top) * pitch : -1;
}

void DrawScrollbar(int y0, int pitch, int visible, int count, int top) {
    if (count <= visible) return;
    const int h = visible * pitch - (pitch > 34 ? pitch - 34 : 0);   // same height as the visible rows
    const int x = 1230, w = 6;
    FillRect(x, y0, w, h, ColPanel);
    int thumb = h * visible / count;
    if (thumb < 24) thumb = 24;
    const int travel = h - thumb;
    const int ty = y0 + travel * top / (count - visible);
    FillRect(x, ty, w, thumb, ColDim);
}

// ---- Drawing ---------------------------------------------------------------------------------
void DrawRow(int y, bool sel, const char *label, const char *value, int bar_percent, uint32_t value_col = 0, int bar_max = dz::MaxPercent) {
    if (y < 0) return;   // scrolled out of view
    if (sel) FillRect(60, y, 1160, 34, ColSel);
    if (sel) FillRect(60, y, 4, 34, ColAccent);
    Text(80, y + 7, label, sel ? ColText : ColDim);
    if (bar_percent >= 0) {
        const int bx = 520, bw = 440;
        FillRect(bx, y + 13, bw, 8, ColField);
        FillRect(bx, y + 13, bw * bar_percent / bar_max, 8, ColAccent);
        Text(1000, y + 7, value, sel ? ColText : ColDim);
    } else {
        Text(520, y + 7, value, value_col ? value_col : (sel ? ColText : ColDim));
    }
}

void DrawModuleStatus() {
    const char *t; uint32_t col;
    if (g_module_state_unknown) { t = "sysmodule: unknown (pm:dmnt unavailable)"; col = ColWarn; }
    else if (g_module_running)  { t = "sysmodule: running";                        col = ColGood; }
    else                        { t = "sysmodule: NOT running";                    col = ColDead; }
    Text(1220 - TextWidth(t), 30, t, col);   // right edge of the right stick panel
}

bool ProcessRunning(u64 program_id, u64 *pid_out = nullptr) {
    u64 pid = 0;
    const bool ok = R_SUCCEEDED(pmdmntGetProcessId(&pid, program_id));
    if (pid_out) *pid_out = ok ? pid : 0;
    return ok;
}

void DrawDebugLine(int y, const char *name, bool ok, const HidAnalogStickState &l, const HidAnalogStickState &r) {
    char b[160];
    if (!ok) { snprintf(b, sizeof b, "%-22s no data", name); Text(60, y, b, ColDim); return; }
    snprintf(b, sizeof b, "%-22s L(%6d,%6d)  R(%6d,%6d)", name, (int)l.x, (int)l.y, (int)r.x, (int)r.y);
    Text(60, y, b, ColText);
}

// Modules Atmosphere should start at boot (atmosphere/contents/<id>/flags/boot2.flag) and whether
// each one is running. Re-scanned about once a second (not every frame: it touches the SD card).
struct FlaggedModule { char name[20]; u64 id; bool running; u64 pid; };
constexpr int MaxFlagged = 10;
FlaggedModule g_flagged[MaxFlagged];
int  g_flagged_count = 0;
bool g_flagged_readable = true;
u64  g_flagged_scan_tick = 0;

void ScanFlaggedModules(bool force) {
    const u64 now = armGetSystemTick();
    if (!force && g_flagged_scan_tick != 0 && armTicksToNs(now - g_flagged_scan_tick) < 1000000000ULL) return;
    g_flagged_scan_tick = now;
    g_flagged_count = 0;
    DIR *d = opendir("sdmc:/atmosphere/contents");
    g_flagged_readable = (d != nullptr);
    if (!d) return;
    while (dirent *e = readdir(d)) {
        if (g_flagged_count >= MaxFlagged) break;
        if (std::strlen(e->d_name) != 16) continue;
        char path[160];
        snprintf(path, sizeof path, "sdmc:/atmosphere/contents/%s/flags/boot2.flag", e->d_name);
        struct stat st;
        if (stat(path, &st) != 0) continue;
        char *endp = nullptr;
        const u64 id = strtoull(e->d_name, &endp, 16);
        if (!endp || *endp != '\0') continue;
        FlaggedModule &m = g_flagged[g_flagged_count++];
        snprintf(m.name, sizeof m.name, "%s", e->d_name);
        m.id = id;
        m.pid = 0;
        m.running = !g_module_state_unknown && ProcessRunning(id, &m.pid);
    }
    closedir(d);
}

// Diagnostic snapshot for bug reports; only written while debug logging is on.
void WriteAppLog(const dz::Config &c) {
    if (!c.logging) return;
    mkdir("sdmc:/config", 0777);
    mkdir(dz::ConfigDir, 0777);
    ScanFlaggedModules(true);
    char path[160];
    snprintf(path, sizeof path, "%s/app_log.txt", dz::ConfigDir);
    FILE *f = fopen(path, "w");
    if (!f) return;
    const u64 up = armTicksToNs(armGetSystemTick()) / 1000000000ULL;
    fprintf(f, "DriftDenialNX app snapshot, %llu s after console boot\n", (unsigned long long)up);
    fprintf(f, "sysmodule: %s", g_module_state_unknown ? "unknown (pm:dmnt unavailable)" : (g_module_running ? "running" : "NOT running"));
    if (g_module_running) fprintf(f, " (pid %llu)", (unsigned long long)g_module_pid);
    fprintf(f, "\nboot2 progress: dmnt %s, ngct %s, memlet %s\n",
            ProcessRunning(0x010000000000000DULL) ? "yes" : "NO", ProcessRunning(0x0100000000000041ULL) ? "yes" : "NO",
            ProcessRunning(0x0100000000000421ULL) ? "yes" : "NO");
    fprintf(f, "\nmodules with boot2.flag (directory order):\n");
    for (int i = 0; i < g_flagged_count; i++) fprintf(f, "  %s  %s (pid %llu)\n", g_flagged[i].name, g_flagged[i].running ? "running" : "NOT running", (unsigned long long)g_flagged[i].pid);
    {
        static const struct { const char *n; u64 id; } ref[] = {
            {"dmnt", 0x010000000000000DULL}, {"memlet", 0x0100000000000421ULL}, {"qlaunch", 0x0100000000001000ULL},
            {"overlayDisp", 0x010000000000100DULL}, {"hid", 0x0100000000000815ULL}, {"fatal", 0x0100000000000034ULL},
        };
        fprintf(f, "\nreference process ids (a gap in the numbers = a process that started and exited):\n");
        for (const auto &r : ref) { u64 pid = 0; const bool ok = ProcessRunning(r.id, &pid); fprintf(f, "  %-12s %s pid %llu\n", r.n, ok ? "running" : "not running", (unsigned long long)pid); }
    }
    if (!g_flagged_readable) fprintf(f, "  (cannot read atmosphere/contents)\n");
    {
        // Atmosphere's boot2 walks this directory entry by entry and stops at the first entry it
        // cannot read, so the full listing (in the order the walk sees it) matters.
        fprintf(f, "\natmosphere/contents entries in directory order (F = has flags/boot2.flag):\n");
        DIR *cd = opendir("sdmc:/atmosphere/contents");
        if (!cd) fprintf(f, "  (cannot open)\n");
        else {
            int n = 0;
            while (dirent *e = readdir(cd)) {
                char fp[200];
                snprintf(fp, sizeof fp, "sdmc:/atmosphere/contents/%.40s/flags/boot2.flag", e->d_name);
                struct stat fst;
                const bool flagged = stat(fp, &fst) == 0;
                fprintf(f, "  %2d %c %s%s [len %u, type %u]\n", n, flagged ? 'F' : ' ', e->d_name,
                        e->d_type == DT_DIR ? "" : "  (NOT a directory)", (unsigned)std::strlen(e->d_name), (unsigned)e->d_type);
                if (++n >= 80) { fprintf(f, "  ...\n"); break; }
            }
            closedir(cd);
        }
    }
    fprintf(f, "\nstart at boot: %s\n", GetBootState() == BootEnabled ? "enabled" : (GetBootState() == BootDisabled ? "disabled (boot2.flag.off)" : "MISSING"));
    fprintf(f, "boot2.flag of this module: ");
    struct stat st;
    snprintf(path, sizeof path, "sdmc:/atmosphere/contents/00FF000044444E58/flags/boot2.flag");
    fprintf(f, "%s\n", stat(path, &st) == 0 ? "present" : "MISSING");
    snprintf(path, sizeof path, "sdmc:/atmosphere/contents/00FF000044444E58/exefs.nsp");
    fprintf(f, "exefs.nsp: %s (%lld bytes)\n", stat(path, &st) == 0 ? "present" : "MISSING", (long long)(stat(path, &st) == 0 ? st.st_size : 0));
    snprintf(path, sizeof path, "sdmc:/atmosphere/contents/00FF000044444E58/mitm.lst");
    fprintf(f, "mitm.lst: %s\n", stat(path, &st) == 0 ? "present (should NOT be)" : "absent");
    snprintf(path, sizeof path, "%s/startup.txt", dz::ConfigDir);
    fprintf(f, "startup.txt: %s\n", stat(path, &st) == 0 ? "present" : "absent");
    fprintf(f, "\ncontrollers:\n");
    for (int i = 0; i < SelectorCount; i++) {
        const int idx = PadIndexForSelector(i);
        char t[96]; PadTitle(t, sizeof t, idx);
        fprintf(f, "  %-44s deadzone L %d%% R %d%%, saturation L %d%% R %d%%, curve L %d%% R %d%%, negative L %d%% R %d%%, rescale L %s R %s\n", t, c.pad[idx].left, c.pad[idx].right, c.pad[idx].sat_left, c.pad[idx].sat_right, c.pad[idx].curve_left, c.pad[idx].curve_right, c.pad[idx].neg_left, c.pad[idx].neg_right, c.pad[idx].rescale_left ? "on" : "off", c.pad[idx].rescale_right ? "on" : "off");
    }
    fclose(f);
}

void DrawDiagnostics(const dz::Config &c, bool dirty, const char *status) {
    FillRect(0, 0, ScreenW, ScreenH, ColBg);
    Text(60, 22, "Diagnostics", ColText, 2);
    DrawModuleStatus();
    if (dirty) Text(480, 30, "unsaved changes", ColWarn);

    // Raw sticks of every style, for the first player slot and the built-in controls.
    {
        char v[96];
        if (g_module_state_unknown) snprintf(v, sizeof v, "Sysmodule: unknown (pm:dmnt unavailable)");
        else if (g_module_running)  snprintf(v, sizeof v, "Sysmodule: running (pid %llu)", (unsigned long long)g_module_pid);
        else                        snprintf(v, sizeof v, "Sysmodule: NOT running");
        Text(60, 80, v, g_module_state_unknown ? ColWarn : (g_module_running ? ColGood : ColDead));
    }
    Text(60, 124, "Raw sticks (before filtering)", ColDim);
    int y = 154;
    HidNpadHandheldState h; HidNpadFullKeyState f; HidNpadJoyDualState d; HidNpadJoyLeftState jl; HidNpadJoyRightState jr;
    bool ok;
    ok = hidGetNpadStatesHandheld(HidNpadIdType_Handheld, &h, 1) > 0;
    DrawDebugLine(y, "Handheld", ok, h.analog_stick_l, h.analog_stick_r); y += 28;
    ok = hidGetNpadStatesFullKey(HidNpadIdType_No1, &f, 1) > 0;
    DrawDebugLine(y, "Player 1  Pro Controller", ok, f.analog_stick_l, f.analog_stick_r); y += 28;
    ok = hidGetNpadStatesJoyDual(HidNpadIdType_No1, &d, 1) > 0;
    DrawDebugLine(y, "Player 1  Joy-Con pair", ok, d.analog_stick_l, d.analog_stick_r); y += 28;
    ok = hidGetNpadStatesJoyLeft(HidNpadIdType_No1, &jl, 1) > 0;
    DrawDebugLine(y, "Player 1  Joy-Con (L)", ok, jl.analog_stick_l, jl.analog_stick_r); y += 28;
    ok = hidGetNpadStatesJoyRight(HidNpadIdType_No1, &jr, 1) > 0;
    DrawDebugLine(y, "Player 1  Joy-Con (R)", ok, jr.analog_stick_l, jr.analog_stick_r); y += 28;

    y += 30;
    Text(60, y, "Connected controllers:", ColDim); y += 26;
    for (int i = 0; i < SelectorCount; i++) {
        const int idx = PadIndexForSelector(i);
        char t[96]; PadTitle(t, sizeof t, idx);
        char b[160];
        snprintf(b, sizeof b, "%-44s deadzone L %d%%  R %d%%", t, c.pad[idx].left, c.pad[idx].right);
        if (IsConnected(idx)) { Text(80, y, b, ColText); y += 22; }
    }

    if (status[0]) Text(60, 660, status, ColWarn);
    Text(60, 690, "(B) back  (ZL) main page  (ZR) options  (+) quit", ColDim);
}

const char *const ThemeModeLabel[dz::ThemeModeCount] = {"Dark", "Light", "Custom"};

void DrawOptions(const dz::Config &c, int osel, bool dirty, const char *status, int &top) {
    FillRect(0, 0, ScreenW, ScreenH, ColBg);
    Text(60, 22, "Options", ColText, 2);
    DrawModuleStatus();
    if (dirty) Text(480, 30, "unsaved changes", ColWarn);

    top = ScrollFollow(top, osel, OptRowCount, OptRowsVisible);
    auto Y = [&](int row) { return RowY(row, top, OptRowsTop, OptRowPitch, OptRowsVisible); };

    char v[96];
    if (g_boot_on_disk == BootMissing) DrawRow(Y(OptBoot), osel == OptBoot, "Start at boot", "not installed (no boot2.flag found)", -1, ColDead);
    else DrawRow(Y(OptBoot), osel == OptBoot, "Start at boot", g_boot_wanted ? "<  enabled  >" : "<  disabled  >", -1);
    DrawRow(Y(OptLogging), osel == OptLogging, "Activate debug logging", c.logging ? "<  yes  >" : "<  no  >", -1, c.logging ? ColWarn : 0);
    {
        const int m = (c.theme >= 0 && c.theme < dz::ThemeModeCount) ? c.theme : dz::ThemeDark;
        snprintf(v, sizeof v, m == dz::ThemeCustom ? "<  %s  >  (A)" : "<  %s  >", ThemeModeLabel[m]);
        DrawRow(Y(OptTheme), osel == OptTheme, "Theme", v, -1);
    }
    DrawRow(Y(OptReboot), osel == OptReboot, "Reboot console", "(A)", -1);
    DrawRow(Y(OptAbout), osel == OptAbout, "About DriftDenialNX", "(A)", -1);

    DrawScrollbar(OptRowsTop, OptRowPitch, OptRowsVisible, OptRowCount, top);

    if (status[0]) Text(60, 660, status, ColWarn);
    Text(60, 690, "(A) confirm  (X) save  (B) back  (ZL) diag  (ZR) main page  (+) quit", ColDim);
}

// ---- Custom colour editor (modal) ---------------------------------------------------------------
// Each color is six hex digits. A starts editing a box: Left/Right move the cursor, Up/Down change the
// digit (L/R by 4), A or B finishes. "Preview" shows the whole app in the edited colors until a button is pressed.
constexpr int EditorRows = dz::ThemeColorCount;   // rows 0..9 = colors, row 10 = the button row
enum EditorButton { BtnSave, BtnCancel, BtnPreview, BtnCount };

struct Editor {
    bool open = false;
    bool editing = false;
    bool previewing = false;
    int  row = 0;
    int  btn = 0;
    int  cursor = 0;
    uint32_t col[dz::ThemeColorCount] = {};
};

void EditorStepDigit(Editor &e, int d) {
    const int shift = (5 - e.cursor) * 4;
    uint32_t &v = e.col[e.row];
    const uint32_t nd = (((v >> shift) & 0xF) + static_cast<uint32_t>(d + 16)) & 0xF;
    v = (v & ~(0xFu << shift)) | (nd << shift);
}

void DrawEditor(const Editor &e) {
    FillRect(0, 0, ScreenW, ScreenH, Rgb(0, 0, 0), 170);   // dim the page behind
    SetPalette(dz::DarkTheme);                            // the dialogue always uses readable colors
    const int mx = 240, my = 50, mw = 800, mh = 620;
    FillRect(mx - 2, my - 2, mw + 4, mh + 4, ColAccent);
    FillRect(mx, my, mw, mh, ColBg);
    Text(mx + 30, my + 16, "Custom theme colours", ColText, 2);
    Text(mx + 30, my + 56, "Colours are html hex values (rrggbb).", ColDim);

    for (int k = 0; k < EditorRows; k++) {
        const int y = my + 90 + k * 38;
        const bool sel = (e.row == k);
        if (sel) { FillRect(mx + 16, y, mw - 32, 34, ColSel); FillRect(mx + 16, y, 4, 34, ColAccent); }
        Text(mx + 34, y + 7, dz::ThemeColorLabel[k], sel ? ColText : ColDim);

        const int bx = mx + 340, bw = 150;
        FillRect(bx, y + 2, bw, 30, ColField);
        char hex[8];
        snprintf(hex, sizeof hex, "#%06x", static_cast<unsigned>(e.col[k] & 0xFFFFFF));
        Text(bx + 12, y + 7, hex, sel ? ColText : ColDim);
        if (sel && e.editing) {
            const int cx = bx + 12 + (1 + e.cursor) * FontW;
            FillRect(cx, y + 5, FontW, 24, ColAccent);
            char one[2] = {hex[1 + e.cursor], 0};
            Text(cx, y + 7, one, ColBg);
        }
        // little preview swatch with a frame
        FillRect(mx + 520, y + 2, 64, 30, ColDim);
        FillRect(mx + 522, y + 4, 60, 26, FromHex(e.col[k]));
    }

    const int by = my + 90 + EditorRows * 38 + 14;
    static const char *const names[BtnCount] = {"Save", "Cancel", "Preview"};
    for (int b = 0; b < BtnCount; b++) {
        const int bx = mx + 70 + b * 240, bw = 200;
        const bool sel = (e.row == EditorRows && e.btn == b);
        FillRect(bx, by, bw, 40, sel ? ColAccent : ColPanel);
        TextCentered(bx + bw / 2, by + 10, names[b], sel ? ColBg : ColText);
    }

    Text(mx + 30, my + mh - 54, e.editing ? "Left/Right cursor   Up/Down digit (L/R: +-4)   A/B done"
                                          : "Up/Down select  A edit/press  B cancel  X: Light  Y: Dark preset", ColDim);
    Text(mx + 30, my + mh - 30, "Save keeps the colours (then press X on the options page to store them).", ColDim);
}

// ---- About box (modal) ----------------------------------------------------------------------------
void DrawAbout() {
    FillRect(0, 0, ScreenW, ScreenH, Rgb(0, 0, 0), 170);   // dim the page behind
    SetPalette(dz::DarkTheme);                            // fixed colors, like the colour editor
    const int mw = 800, mh = 450, mx = (ScreenW - mw) / 2, my = (ScreenH - mh) / 2;
    FillRect(mx - 2, my - 2, mw + 4, mh + 4, ColAccent);
    FillRect(mx, my, mw, mh, ColBg);

    const int lx = mx + 40, ly = my + (mh - LogoH) / 2;
    for (int y = 0; y < LogoH; y++) {
        for (int x = 0; x < LogoW; x++) {
            const uint8_t *p = &LogoData[(y * LogoW + x) * 3];
            Blend(lx + x, ly + y, Rgb(p[0], p[1], p[2]), 255);
        }
    }

    const int cx = lx + LogoW + 40 + (mx + mw - 30 - (lx + LogoW + 40)) / 2;   // center of the text area on the right
    char t[64];
    snprintf(t, sizeof t, "DriftDenialNX %s", AppVersion);
    TextCentered(cx, my + 40, t, ColText, 2);
    TextCentered(cx, my + 90, "By xdpirate (and Claude)", ColText);
    TextCentered(cx, my + 140, "https://github.com/xdpirate/DriftDenialNX", ColAccent);

    // QR code to the repository: whole-pixel modules (crisp), dark on white with a 4-module quiet zone.
    constexpr int QrScale = 6, QrQuiet = 4;
    const int qs = (QrN + 2 * QrQuiet) * QrScale;
    const int qx = cx - qs / 2, qy = my + 176;
    FillRect(qx, qy, qs, qs, Rgb(255, 255, 255));
    for (int y = 0; y < QrN; y++) {
        for (int x = 0; x < QrN; x++) {
            if (QrRows[y][x] == '#') FillRect(qx + (QrQuiet + x) * QrScale, qy + (QrQuiet + y) * QrScale, QrScale, QrScale, Rgb(0, 0, 0));
        }
    }
}

// ---- Reboot confirmation (modal) -------------------------------------------------------------------
void DrawReboot(bool unsaved) {
    FillRect(0, 0, ScreenW, ScreenH, Rgb(0, 0, 0), 170);
    SetPalette(dz::DarkTheme);
    const int mw = 700, mh = 200, mx = (ScreenW - mw) / 2, my = (ScreenH - mh) / 2;
    FillRect(mx - 2, my - 2, mw + 4, mh + 4, ColAccent);
    FillRect(mx, my, mw, mh, ColBg);
    TextCentered(ScreenW / 2, my + 32, "Reboot console", ColText, 2);
    if (unsaved) {
        TextCentered(ScreenW / 2, my + 100, "You have unsaved changes.", ColWarn);
        TextCentered(ScreenW / 2, my + 150, "(A) reboot anyway  (X) save then reboot  (B) cancel", ColDim);
    } else {
        TextCentered(ScreenW / 2, my + 100, "Reboot the console now?", ColText);
        TextCentered(ScreenW / 2, my + 150, "(A) reboot  (B) cancel", ColDim);
    }
}

// ---- Automatic calibration (modal) ------------------------------------------------------------------
// Step 1 measures how far the resting stick wanders from the center (drift) for 3 seconds and suggests a
// deadzone just above it. Step 2 has the user rotate the stick around its edge to measure how far it really
// reaches in every direction and suggests a saturation point. Nothing is changed until the user confirms.
enum CalStep { CalRestReady, CalRest, CalRange, CalResult };
enum CalTarget { CalLeft, CalRight, CalBoth, CalTargetCount };
constexpr u64 CalGraceNs   = 1000000000ULL;   // time to take the thumb off the stick after pressing A (not measured)
constexpr u64 CalMeasureNs = 3000000000ULL;   // the resting measurement itself
const char *const CalTargetLabel[CalTargetCount] = {"Left stick", "Right stick", "Both sticks"};

struct Calib {
    bool open = false;
    int  step = CalRestReady;
    int  target = CalLeft;
    int  pad_idx = 0;
    u64  t0_ns = 0;                                  // when the resting measurement was started
    float rest_max[2] = {};                          // largest resting distance from the center (fraction of full travel)
    float sector_max[2][dz::CalSectors] = {};        // farthest the stick got in each direction (fraction of full travel)
    bool  range_done = false;                        // false when the range step was skipped
    const char *note = "";                           // short warning shown under the preview
    // Results
    int   sug_dz[2] = {};   bool dz_clamped[2] = {};
    int   sug_sat[2] = {};  bool has_sat[2] = {};    float reach[2] = {};
};

bool CalUses(const Calib &c, int stick) { return c.target == CalBoth || c.target == stick; }

int CalReached(const Calib &c, int stick) {
    int n = 0;
    for (int k = 0; k < dz::CalSectors; k++) if (c.sector_max[stick][k] >= dz::CalReachMin) n++;
    return n;
}

bool CalRangeComplete(const Calib &c) {
    for (int s = 0; s < 2; s++) if (CalUses(c, s) && CalReached(c, s) < dz::CalSectors) return false;
    return true;
}

// Called every frame with the raw sticks; collects measurements and moves from step 1 to step 2.
void CalSample(Calib &c, StickView l, StickView r, u64 now_ns) {
    const StickView v[2] = {l, r};
    if (c.step == CalRest) {
        const u64 el = now_ns - c.t0_ns;
        if (el >= CalGraceNs) {
            for (int s = 0; s < 2; s++) {
                if (!CalUses(c, s)) continue;
                const float f = dz::StickFraction(v[s].x, v[s].y);
                if (f > c.rest_max[s]) c.rest_max[s] = f;
            }
        }
        if (el >= CalGraceNs + CalMeasureNs) c.step = CalRange;
    } else if (c.step == CalRange) {
        for (int s = 0; s < 2; s++) {
            if (!CalUses(c, s)) continue;
            const float f = dz::StickFraction(v[s].x, v[s].y);
            if (f < 0.05f) continue;   // near the center the direction is meaningless
            float &m = c.sector_max[s][dz::CalSector(v[s].x, v[s].y)];
            if (f > m) m = f;
        }
        if (CalRangeComplete(c)) c.note = "";
    }
}

void CalCompute(Calib &c, const dz::PadConfig &pc) {
    for (int s = 0; s < 2; s++) {
        if (!CalUses(c, s)) continue;
        c.sug_dz[s] = dz::SuggestDeadzone(c.rest_max[s], &c.dz_clamped[s]);
        c.has_sat[s] = false;
        if (c.range_done) {
            float reach = 2.0f;   // the weakest direction decides: every direction should be able to reach full
            for (int k = 0; k < dz::CalSectors; k++) if (c.sector_max[s][k] < reach) reach = c.sector_max[s][k];
            c.reach[s] = reach > 1.0f ? 1.0f : reach;
            c.has_sat[s] = dz::SuggestSaturation(c.reach[s], c.sug_dz[s], s == 0 ? pc.rescale_left : pc.rescale_right, c.sug_sat[s]);
        }
    }
}

void CalApply(const Calib &c, dz::PadConfig &pc) {
    if (CalUses(c, 0)) { pc.left  = c.sug_dz[0]; if (c.has_sat[0]) pc.sat_left  = c.sug_sat[0]; }
    if (CalUses(c, 1)) { pc.right = c.sug_dz[1]; if (c.has_sat[1]) pc.sat_right = c.sug_sat[1]; }
}

// A small stick preview. Step 1: the red ring is the largest resting distance measured so far.
// Step 2: the marks around the ring light up once a direction has been reached, and the dots show how far out.
void DrawCalStick(float cx, float cy, float R, StickView v, const Calib &c, int stick) {
    Circle(cx, cy, R, 0, ColField);
    Circle(cx, cy, R, 2, ColDim);
    FillRect((int)cx - (int)R, (int)cy, (int)(2 * R), 1, ColDim, 70);
    FillRect((int)cx, (int)cy - (int)R, 1, (int)(2 * R), ColDim, 70);

    if (c.step == CalRest && c.rest_max[stick] > 0.0f) {
        const float rr = c.rest_max[stick] > 1.0f ? 1.0f : c.rest_max[stick];
        Circle(cx, cy, R * rr, 0, ColDead, 90);
        Circle(cx, cy, R * rr, 2, ColDead);
    }
    if (c.step == CalRange) {
        const float pi = 3.14159265f;
        for (int k = 0; k < dz::CalSectors; k++) {
            const float a = -pi + (k + 0.5f) * 2.0f * pi / dz::CalSectors;
            const float ca = std::cos(a), sa = -std::sin(a);   // screen y points down
            const bool lit = c.sector_max[stick][k] >= dz::CalReachMin;
            FillRect((int)(cx + ca * (R + 16)) - 5, (int)(cy + sa * (R + 16)) - 5, 10, 10, lit ? ColGood : ColDim, lit ? 255 : 90);
            if (c.sector_max[stick][k] > 0.0f) {
                const float m = c.sector_max[stick][k] > 1.0f ? 1.0f : c.sector_max[stick][k];
                Circle(cx + ca * R * m, cy + sa * R * m, 3, 0, ColAccent);
            }
        }
    }

    float fx = v.x / dz::StickMax, fy = v.y / dz::StickMax;
    const float m = std::sqrt(fx * fx + fy * fy);
    if (m > 1.0f) { fx /= m; fy /= m; }
    Circle(cx + fx * R, cy - fy * R, 7, 0, ColAccent);
}

void DrawCalibrate(const Calib &c, StickView l, StickView r, u64 now_ns) {
    FillRect(0, 0, ScreenW, ScreenH, Rgb(0, 0, 0), 170);   // dim the page behind
    SetPalette(dz::DarkTheme);                            // fixed colors, like the other dialogues
    const int mw = 900, mh = 560, mx = (ScreenW - mw) / 2, my = (ScreenH - mh) / 2;
    FillRect(mx - 2, my - 2, mw + 4, mh + 4, ColAccent);
    FillRect(mx, my, mw, mh, ColBg);

    const bool both = (c.target == CalBoth);
    char t[96];
    snprintf(t, sizeof t, "Calibrating %s", c.target == CalLeft ? "left stick" : (c.target == CalRight ? "right stick" : "both sticks"));
    TextCentered(mx + mw / 2, my + 22, t, ColText, 2);
    TextCentered(mx + mw / 2 + 1, my + 22, t, ColText, 2);   // drawn twice, 1 px apart: bold

    const char *stick_word = both ? "sticks" : "stick";
    const char *step_line = c.step == CalRange ? "Step 2 of 2  -  stick range"
                          : c.step == CalResult ? "Results"
                                                : "Step 1 of 2  -  resting drift";
    TextCentered(mx + mw / 2, my + 76, step_line, ColDim);

    const int cx_mid = mx + mw / 2;
    const char *help[3] = {"", "", ""};
    char big[64] = "";
    uint32_t big_col = ColAccent;
    const char *bottom = "(B) cancel";

    if (c.step != CalResult) {
        const int cy = my + 212, R = 85;
        const StickView v[2] = {l, r};
        const int n = both ? 2 : 1;
        for (int i = 0; i < n; i++) {
            const int s = both ? i : (c.target == CalRight ? 1 : 0);
            const int cx = both ? (i == 0 ? cx_mid - 190 : cx_mid + 190) : cx_mid;
            DrawCalStick((float)cx, (float)cy, (float)R, v[s], c, s);
            char info[64];
            if (c.step == CalRange) snprintf(info, sizeof info, "directions reached: %d / %d", CalReached(c, s), dz::CalSectors);
            else if (c.step == CalRest) snprintf(info, sizeof info, "largest drift: %.1f%%", c.rest_max[s] * 100.0f);
            else snprintf(info, sizeof info, "now: %.1f%% from center", dz::StickFraction(v[s].x, v[s].y) * 100.0f);
            if (both) {
                char lab[80]; snprintf(lab, sizeof lab, "%s   %s", s == 0 ? "LEFT" : "RIGHT", info);
                TextCentered(cx, cy + R + 30, lab, ColDim);
            } else {
                TextCentered(cx, cy + R + 30, info, ColDim);
            }
        }
        if (c.step == CalRestReady) {
            help[0] = both ? "Let go of both sticks and leave them completely untouched." : "Let go of the stick and leave it completely untouched.";
            help[1] = "If it drifts, let it sit where it drifts to: that drift is what is measured.";
            help[2] = "Press A to start. The measurement takes 3 seconds.";
            bottom = "(A) start  (B) cancel";
        } else if (c.step == CalRest) {
            const u64 el = now_ns - c.t0_ns;
            if (el < CalGraceNs) {
                snprintf(big, sizeof big, "Let go...");
            } else {
                const float left_s = (float)(CalGraceNs + CalMeasureNs - (el < CalGraceNs + CalMeasureNs ? el : CalGraceNs + CalMeasureNs)) / 1.0e9f;
                snprintf(big, sizeof big, "Measuring...  %.1f s", left_s);
            }
            help[0] = both ? "Do not touch the sticks." : "Do not touch the stick.";
            help[1] = "The largest drift seen during these 3 seconds is what counts.";
        } else {
            help[0] = both ? "Push both sticks as far as they will go, then rotate them slowly around the edge."
                           : "Push the stick as far as it will go, then rotate it slowly around the edge.";
            help[1] = "Make one or two slow, full circles. A mark lights up for each direction you reach.";
            help[2] = "Press A when every mark is lit, or X to skip this step.";
            bottom = "(A) done  (X) skip  (B) cancel";
            (void)stick_word;
        }
        if (big[0]) TextCentered(cx_mid, my + 360, big, big_col, 2);
        else if (c.note[0]) TextCentered(cx_mid, my + 372, c.note, ColWarn);
        for (int i = 0; i < 3; i++) if (help[i][0]) TextCentered(cx_mid, my + 424 + i * 24, help[i], ColText);
    } else {
        int y = my + 120;
        for (int s = 0; s < 2; s++) {
            if (!CalUses(c, s)) continue;
            char line[128];
            Text(mx + 70, y, s == 0 ? "Left stick" : "Right stick", ColText); y += 26;
            if (c.sug_dz[s] == 0) snprintf(line, sizeof line, "Resting drift: %.1f%%   ->   no deadzone needed (0%%)", c.rest_max[s] * 100.0f);
            else snprintf(line, sizeof line, "Resting drift: %.1f%%   ->   suggested deadzone: %d%%", c.rest_max[s] * 100.0f, c.sug_dz[s]);
            Text(mx + 90, y, line, ColText); y += 24;
            if (c.dz_clamped[s]) { Text(mx + 90, y, "The drift is more than a deadzone can hide (limit 50%).", ColWarn); y += 24; }
            if (!c.range_done) {
                Text(mx + 90, y, "Range step skipped: saturation point stays as it is.", ColDim);
            } else if (c.has_sat[s]) {
                snprintf(line, sizeof line, "Reach at the edge: %.0f%%   ->   suggested saturation point: %d%%", c.reach[s] * 100.0f, c.sug_sat[s]);
                Text(mx + 90, y, line, ColText);
            } else {
                Text(mx + 90, y, "The stick hardly leaves the deadzone: saturation point stays as it is.", ColWarn);
            }
            y += 44;
        }
        TextCentered(cx_mid, my + mh - 110, "Apply these values?", ColAccent, 2);
        bottom = "(A) apply  (B) discard";
    }
    TextCentered(cx_mid, my + mh - 36, bottom, ColDim);
}

void DrawMain(const dz::Config &c, int sel, int psel, bool dirty, const char *status, StickView l, StickView r, bool have_sticks, bool preview, int &top, int cal_target) {
    FillRect(0, 0, ScreenW, ScreenH, ColBg);
    Text(60, 22, "DriftDenialNX", ColText, 2);
    Text(60 + TextWidth("DriftDenialNX", 2) + 12, 42, AppVersion, ColDim);
    DrawModuleStatus();
    if (dirty) Text(480, 30, "unsaved changes", ColWarn);

    const int idx = PadIndexForSelector(psel);
    const dz::PadConfig &pc = c.pad[idx];
    DrawStickPanel(60, 66, 560, preview ? "LEFT STICK (preview)" : "LEFT STICK (live)", l, pc.left, pc.sat_left, pc.curve_left, pc.neg_left, pc.rescale_left, preview, ColAccent);
    DrawStickPanel(660, 66, 560, preview ? "RIGHT STICK (preview)" : "RIGHT STICK (live)", r, pc.right, pc.sat_right, pc.curve_right, pc.neg_right, pc.rescale_right, preview, ColAccent);
    if (!have_sticks) TextCentered(ScreenW / 2, 380, "no controller connected in this slot", ColWarn);

    top = ScrollFollow(top, sel, RowCount, MainRowsVisible);
    auto Y = [&](int row) { return RowY(row, top, MainRowsTop, MainRowPitch, MainRowsVisible); };

    char v[128], t[96];
    PadTitle(t, sizeof t, idx);
    snprintf(v, sizeof v, "<  %s  >", t);
    DrawRow(Y(RowPad), sel == RowPad, "Controller", v, -1, IsConnected(idx) ? ColGood : ColDim);
    snprintf(v, sizeof v, "<  %s  >  (A)", CalTargetLabel[cal_target]);
    DrawRow(Y(RowCalibrate), sel == RowCalibrate, "Auto-calibration", v, -1);
    if (pc.left)  snprintf(v, sizeof v, "%d%%", pc.left);  else snprintf(v, sizeof v, "off");
    DrawRow(Y(RowLeft), sel == RowLeft, "Deadzone (left stick)", v, pc.left);
    if (pc.right) snprintf(v, sizeof v, "%d%%", pc.right); else snprintf(v, sizeof v, "off");
    DrawRow(Y(RowRight), sel == RowRight, "Deadzone (right stick)", v, pc.right);
    if (pc.sat_left >= dz::MaxSaturation) snprintf(v, sizeof v, "100%%  (no change)"); else snprintf(v, sizeof v, "%d%%", pc.sat_left);
    DrawRow(Y(RowSatLeft), sel == RowSatLeft, "Saturation point (left stick)", v, pc.sat_left, 0, dz::MaxSaturation);
    if (pc.sat_right >= dz::MaxSaturation) snprintf(v, sizeof v, "100%%  (no change)"); else snprintf(v, sizeof v, "%d%%", pc.sat_right);
    DrawRow(Y(RowSatRight), sel == RowSatRight, "Saturation point (right stick)", v, pc.sat_right, 0, dz::MaxSaturation);
    if (pc.neg_left)  snprintf(v, sizeof v, "%d%%", pc.neg_left);  else snprintf(v, sizeof v, "off");
    DrawRow(Y(RowNegLeft), sel == RowNegLeft, "Negative deadzone (left stick)", v, pc.neg_left, 0, dz::MaxNegative);
    if (pc.neg_right) snprintf(v, sizeof v, "%d%%", pc.neg_right); else snprintf(v, sizeof v, "off");
    DrawRow(Y(RowNegRight), sel == RowNegRight, "Negative deadzone (right stick)", v, pc.neg_right, 0, dz::MaxNegative);
    if (pc.curve_left == 0)  snprintf(v, sizeof v, "0%% (off)");  else snprintf(v, sizeof v, "%+d%%", pc.curve_left);
    DrawRow(Y(RowCurveLeft), sel == RowCurveLeft, "Response curve (left stick)", v, pc.curve_left + dz::MaxCurve, 0, 2 * dz::MaxCurve);
    if (pc.curve_right == 0) snprintf(v, sizeof v, "0%% (off)");  else snprintf(v, sizeof v, "%+d%%", pc.curve_right);
    DrawRow(Y(RowCurveRight), sel == RowCurveRight, "Response curve (right stick)", v, pc.curve_right + dz::MaxCurve, 0, 2 * dz::MaxCurve);
    DrawRow(Y(RowRescaleLeft), sel == RowRescaleLeft, "Rescale (left stick)", pc.rescale_left ? "on" : "off", -1);
    DrawRow(Y(RowRescaleRight), sel == RowRescaleRight, "Rescale (right stick)", pc.rescale_right ? "on" : "off", -1);
    DrawRow(Y(RowCopyAll), sel == RowCopyAll, "Copy above settings to all controller slots", "(A)", -1);

    DrawScrollbar(MainRowsTop, MainRowPitch, MainRowsVisible, RowCount, top);

    if (status[0]) Text(60, 660, status, ColWarn);
    Text(60, 690, "(A) confirm  (X) save  (Y) reset  (L/R) fast change  (ZL) diag  (ZR) options  (-) toggle preview  (+) quit", ColDim);
}

int WrapSel(int v, int n) { return ((v % n) + n) % n; }

}  // namespace

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    // Support all 8 player slots (plus handheld) so every connected controller can be shown.
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    bool pm_ok = R_SUCCEEDED(pmdmntInitialize());
    int page = PageMain;
    Editor ed;

    Framebuffer fb;
    framebufferCreate(&fb, nwindowGetDefault(), ScreenW, ScreenH, PIXEL_FORMAT_RGBA_8888, 2);
    framebufferMakeLinear(&fb);

    dz::Config cfg;
    dz::Config saved;
    char status[120] = "";
    if (LoadFromSd(cfg)) { snprintf(status, sizeof status, "Loaded settings from SD card."); }
    else                 { snprintf(status, sizeof status, "No saved settings yet (filters off)."); }
    saved = cfg;

    bool app_log_written = false;
    int sel = 0, osel = 0;
    int main_top = 0, opt_top = 0;   // first visible row of the scrollable lists
    int psel = 0;               // selector index (0 = built-in)
    bool psel_chosen = false;   // picked a default (first connected controller) yet?
    bool confirm_quit = false;
    u64 last_tick_write = 0;
    u64 rep_next_ns = 0;        // key repeat for the sliders: when the next repeat fires (0 = none)
    int rep_sel = -1;
    Calib cal;
    int cal_target = CalLeft;   // what the "Automatically calibrate" row will calibrate
    bool about_open = false;    // About box (modal)
    bool reboot_open = false;   // reboot confirmation (modal)
    bool reboot_unsaved = false;
    g_boot_on_disk = GetBootState();
    g_boot_wanted = (g_boot_on_disk == BootEnabled);
    auto Unsaved = [&]() { return !SameConfig(cfg, saved) || BootPending(); };
    // Writes the config and applies the pending boot flag change. Returns true on success.
    auto DoSave = [&]() {
        if (!SaveToSd(cfg)) {
            snprintf(status, sizeof status, "SAVE FAILED (is the SD card writable?)");
            return false;
        }
        saved = cfg;
        if (BootPending()) {
            if (SetBootEnabled(g_boot_wanted)) {
                g_boot_on_disk = g_boot_wanted ? BootEnabled : BootDisabled;
                snprintf(status, sizeof status, g_boot_wanted ? "Saved. Start at boot enabled (applies after a reboot)." : "Saved. Start at boot disabled (applies after a reboot).");
                WriteAppLog(cfg);
            } else {
                g_boot_wanted = (g_boot_on_disk == BootEnabled);
                snprintf(status, sizeof status, "Saved, but could not rename the boot flag on the SD card.");
                return false;
            }
        } else {
            snprintf(status, sizeof status, "Saved.");
        }
        return true;
    };
    bool preview_mode = false;  // main page: show what games see instead of the live stick
    int exit_countdown = -1;    // frames until the app closes itself after stopping the sysmodule

    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);

        if (!pm_ok) g_module_state_unknown = true;
        if (pm_ok) {
            u64 pid = 0;
            g_module_running = R_SUCCEEDED(pmdmntGetProcessId(&pid, ModuleProgramId));
            g_module_pid = g_module_running ? pid : 0;
        }

        if (!app_log_written) { app_log_written = true; WriteAppLog(cfg); }

        // Start on the first connected controller (built-in controls win), once.
        if (!psel_chosen) {
            for (int i = 0; i < SelectorCount; i++) {
                if (IsConnected(PadIndexForSelector(i))) { psel = i; psel_chosen = true; break; }
            }
        }

        if (exit_countdown >= 0) {
            if (--exit_countdown < 0) break;
        } else {
            if (cal.open) {
                const u64 cnow = armTicksToNs(armGetSystemTick());
                if (down & HidNpadButton_B) {
                    cal.open = false;
                    snprintf(status, sizeof status, "Calibration cancelled. Nothing was changed.");
                } else if (cal.step == CalRestReady) {
                    if (down & HidNpadButton_A) { cal.step = CalRest; cal.t0_ns = cnow; }
                } else if (cal.step == CalRange) {
                    if (down & HidNpadButton_A) {
                        if (CalRangeComplete(cal)) {
                            cal.range_done = true;
                            CalCompute(cal, cfg.pad[cal.pad_idx]);
                            cal.step = CalResult;
                        } else {
                            cal.note = "Not every direction has been reached yet. Keep rotating.";
                        }
                    } else if (down & HidNpadButton_X) {
                        cal.range_done = false;
                        CalCompute(cal, cfg.pad[cal.pad_idx]);
                        cal.step = CalResult;
                    }
                } else if (cal.step == CalResult) {
                    if (down & HidNpadButton_A) {
                        CalApply(cal, cfg.pad[cal.pad_idx]);
                        cal.open = false;
                        snprintf(status, sizeof status, "Calibration applied. Press X to save.");
                    }
                }
            } else if (about_open) {
                if (down & (HidNpadButton_A | HidNpadButton_B)) about_open = false;
            } else if (reboot_open) {
                if (down & HidNpadButton_B) {
                    reboot_open = false;
                } else if (down & HidNpadButton_A) {
                    reboot_open = false;
                    RebootConsole();
                    snprintf(status, sizeof status, "Could not reboot the console.");
                } else if ((down & HidNpadButton_X) && reboot_unsaved) {
                    reboot_open = false;
                    if (DoSave()) {
                        RebootConsole();
                        snprintf(status, sizeof status, "Saved, but could not reboot the console.");
                    }
                }
            } else if (ed.open) {
                // Modal colour editor: it owns all input while it is open.
                if (ed.previewing) {
                    if (down) ed.previewing = false;
                } else if (ed.editing) {
                    if (down & HidNpadButton_Left)  ed.cursor = ed.cursor > 0 ? ed.cursor - 1 : 0;
                    if (down & HidNpadButton_Right) ed.cursor = ed.cursor < 5 ? ed.cursor + 1 : 5;
                    if (down & HidNpadButton_Up)    EditorStepDigit(ed, +1);
                    if (down & HidNpadButton_Down)  EditorStepDigit(ed, -1);
                    if (down & HidNpadButton_R)     EditorStepDigit(ed, +4);
                    if (down & HidNpadButton_L)     EditorStepDigit(ed, -4);
                    if (down & (HidNpadButton_A | HidNpadButton_B)) ed.editing = false;
                } else {
                    if (down & HidNpadButton_Up)   ed.row = WrapSel(ed.row - 1, EditorRows + 1);
                    if (down & HidNpadButton_Down) ed.row = WrapSel(ed.row + 1, EditorRows + 1);
                    if (down & HidNpadButton_B) ed.open = false;
                    if (ed.row < EditorRows) {
                        if (down & HidNpadButton_A) { ed.editing = true; ed.cursor = 0; }
                        if (down & HidNpadButton_X) { for (int k = 0; k < dz::ThemeColorCount; k++) ed.col[k] = dz::LightTheme[k]; }
                        if (down & HidNpadButton_Y) { for (int k = 0; k < dz::ThemeColorCount; k++) ed.col[k] = dz::DarkTheme[k]; }
                    } else {
                        if (down & HidNpadButton_Left)  ed.btn = WrapSel(ed.btn - 1, BtnCount);
                        if (down & HidNpadButton_Right) ed.btn = WrapSel(ed.btn + 1, BtnCount);
                        if (down & HidNpadButton_A) {
                            if (ed.btn == BtnSave) {
                                for (int k = 0; k < dz::ThemeColorCount; k++) cfg.custom[k] = ed.col[k];
                                cfg.theme = dz::ThemeCustom;
                                ed.open = false;
                                snprintf(status, sizeof status, "Custom colours applied. Press X to save them to the SD card.");
                            } else if (ed.btn == BtnCancel) {
                                ed.open = false;
                                snprintf(status, sizeof status, "Colour changes discarded.");
                            } else {
                                ed.previewing = true;
                            }
                        }
                    }
                }
            } else {
            if (down & HidNpadButton_ZL) { page = (page == PageDiag) ? PageMain : PageDiag; confirm_quit = false; if (page == PageDiag) WriteAppLog(cfg); }
            if (down & HidNpadButton_ZR) { page = (page == PageOptions) ? PageMain : PageOptions; confirm_quit = false; }
            // B goes back to the main page from the diagnostics and options pages (modals handle B before this point).
            if ((down & HidNpadButton_B) && page != PageMain) { page = PageMain; confirm_quit = false; }

            if (page == PageDiag) {
                // Diagnostics only: nothing to change here.
            } else if (page == PageOptions) {
                if (down & HidNpadButton_Up)   osel = WrapSel(osel - 1, OptRowCount);
                if (down & HidNpadButton_Down) osel = WrapSel(osel + 1, OptRowCount);
                const bool lr = (down & (HidNpadButton_Left | HidNpadButton_Right)) != 0;
                if (osel == OptTheme && lr) {
                    cfg.theme = WrapSel(cfg.theme + ((down & HidNpadButton_Left) ? -1 : 1), dz::ThemeModeCount);
                    confirm_quit = false;
                }
                if (osel == OptBoot && (lr || (down & HidNpadButton_A))) {
                    if (g_boot_on_disk == BootMissing) {
                        snprintf(status, sizeof status, "No boot2.flag found for the sysmodule. Reinstall it into atmosphere/contents.");
                    } else {
                        g_boot_wanted = !g_boot_wanted;
                    }
                    confirm_quit = false;
                }
                if (osel == OptLogging && (lr || (down & HidNpadButton_A))) {
                    cfg.logging = !cfg.logging;
                    WriteAppLog(cfg);
                    confirm_quit = false;
                }
                if (down & HidNpadButton_A) {
                    confirm_quit = false;
                    if (osel == OptTheme) {
                        if (cfg.theme == dz::ThemeCustom) {
                            ed = Editor{};
                            ed.open = true;
                            for (int k = 0; k < dz::ThemeColorCount; k++) ed.col[k] = cfg.custom[k];
                        } else {
                            cfg.theme = WrapSel(cfg.theme + 1, dz::ThemeModeCount);
                        }
                    } else if (osel == OptReboot) {
                        reboot_unsaved = Unsaved();
                        reboot_open = true;
                    } else if (osel == OptAbout) {
                        about_open = true;
                    }
                }
            } else {
                if (down & HidNpadButton_Up)   sel = WrapSel(sel - 1, RowCount);
                if (down & HidNpadButton_Down) sel = WrapSel(sel + 1, RowCount);

                int delta = 0;
                if (down & HidNpadButton_Left)  delta = -1;
                if (down & HidNpadButton_Right) delta = +1;
                if (down & HidNpadButton_L)     delta = -5;
                if (down & HidNpadButton_R)     delta = +5;

                // Hold Left/Right/L/R on a slider row to repeat after a short delay.
                {
                    constexpr u64 RepeatMask = HidNpadButton_Left | HidNpadButton_Right | HidNpadButton_L | HidNpadButton_R;
                    constexpr u64 RepeatDelayNs = 400000000ULL, RepeatIntervalNs = 60000000ULL;
                    const u64 held = padGetButtons(&pad) & RepeatMask;
                    const u64 tns = armTicksToNs(armGetSystemTick());
                    const bool slider = (sel == RowLeft || sel == RowRight || sel == RowSatLeft || sel == RowSatRight || sel == RowNegLeft || sel == RowNegRight || sel == RowCurveLeft || sel == RowCurveRight);
                    if (down & RepeatMask) { rep_next_ns = tns + RepeatDelayNs; rep_sel = sel; }
                    if (!held) {
                        rep_next_ns = 0;
                    } else if (delta == 0 && slider && rep_sel == sel && rep_next_ns != 0 && tns >= rep_next_ns) {
                        if (held & HidNpadButton_Left)       delta = -1;
                        else if (held & HidNpadButton_Right) delta = +1;
                        else if (held & HidNpadButton_L)     delta = -5;
                        else if (held & HidNpadButton_R)     delta = +5;
                        rep_next_ns = tns + RepeatIntervalNs;
                    }
                }

                dz::PadConfig &pc = cfg.pad[PadIndexForSelector(psel)];
                if (delta != 0) {
                    confirm_quit = false;
                    if (sel == RowPad) {
                        psel = WrapSel(psel + (delta < 0 ? -1 : 1), SelectorCount);
                    } else if (sel == RowCalibrate) {
                        cal_target = WrapSel(cal_target + (delta < 0 ? -1 : 1), CalTargetCount);
                    } else if (sel == RowLeft || sel == RowRight) {
                        int &p = (sel == RowLeft) ? pc.left : pc.right;
                        p += delta;
                        if (p < 0) p = 0;
                        if (p > dz::MaxPercent) p = dz::MaxPercent;
                    } else if (sel == RowSatLeft || sel == RowSatRight) {
                        int &p = (sel == RowSatLeft) ? pc.sat_left : pc.sat_right;
                        p += delta;
                        if (p < 0) p = 0;
                        if (p > dz::MaxSaturation) p = dz::MaxSaturation;
                    } else if (sel == RowNegLeft || sel == RowNegRight) {
                        int &p = (sel == RowNegLeft) ? pc.neg_left : pc.neg_right;
                        p += delta;
                        if (p < 0) p = 0;
                        if (p > dz::MaxNegative) p = dz::MaxNegative;
                    } else if (sel == RowCurveLeft || sel == RowCurveRight) {
                        int &p = (sel == RowCurveLeft) ? pc.curve_left : pc.curve_right;
                        p += delta;
                        if (p < -dz::MaxCurve) p = -dz::MaxCurve;
                        if (p > dz::MaxCurve) p = dz::MaxCurve;
                    } else if (sel == RowRescaleLeft) {
                        pc.rescale_left = !pc.rescale_left;
                    } else if (sel == RowRescaleRight) {
                        pc.rescale_right = !pc.rescale_right;
                    }
                }
                if (down & HidNpadButton_A) {
                    confirm_quit = false;
                    if (sel == RowRescaleLeft) pc.rescale_left = !pc.rescale_left;
                    else if (sel == RowRescaleRight) pc.rescale_right = !pc.rescale_right;
                    else if (sel == RowPad) psel = WrapSel(psel + 1, SelectorCount);
                    else if (sel == RowCalibrate) {
                        StickView ta{}, tb{};
                        if (ReadSticks(PadIndexForSelector(psel), ta, tb)) {
                            cal = Calib{};
                            cal.open = true;
                            cal.target = cal_target;
                            cal.pad_idx = PadIndexForSelector(psel);
                            status[0] = '\0';
                        } else {
                            snprintf(status, sizeof status, "No controller connected in this slot, so there is nothing to calibrate.");
                        }
                    }
                    else if (sel == RowCopyAll) {
                        const dz::PadConfig src = pc;
                        for (int i = 0; i < dz::PadCount; i++) cfg.pad[i] = src;
                        snprintf(status, sizeof status, "Copied these settings to every controller slot. Press X to save.");
                    }
                }
                if (down & HidNpadButton_Y) {
                    const dz::Config keep = cfg;   // Y resets the per-controller values only
                    cfg = dz::Config{};
                    cfg.logging = keep.logging;
                    cfg.theme = keep.theme;
                    for (int k = 0; k < dz::ThemeColorCount; k++) cfg.custom[k] = keep.custom[k];
                    status[0] = '\0';
                    confirm_quit = false;
                }
            }

            if (down & HidNpadButton_X) {
                DoSave();
                confirm_quit = false;
            }

            if ((down & HidNpadButton_Minus) && page == PageMain) preview_mode = !preview_mode;

            if (down & HidNpadButton_Plus) {
                if (!Unsaved() || confirm_quit) break;
                confirm_quit = true;
                snprintf(status, sizeof status, "Unsaved changes! Press + again to quit anyway, X to save.");
            }
            }  // !ed.open
        }

        // Tell the sysmodule we are open so it passes raw input through (~4x/second).
        const u64 now = armGetSystemTick();
        if (last_tick_write == 0 || armTicksToNs(now - last_tick_write) > 250000000ULL) {
            PingSysmodule(g_module_running);
            last_tick_write = now;
        }

        // Sticks of the selected controller.
        StickView l{}, r{};
        const bool have_sticks = ReadSticks(PadIndexForSelector(psel), l, r);
        const u64 frame_ns = armTicksToNs(armGetSystemTick());
        if (cal.open) {
            if (!have_sticks) {
                cal.open = false;
                snprintf(status, sizeof status, "The controller was disconnected. Calibration cancelled.");
            } else {
                CalSample(cal, l, r, frame_ns);
            }
        }

        u32 stride_bytes;
        g_px = static_cast<u32 *>(framebufferBegin(&fb, &stride_bytes));
        g_stride = stride_bytes / 4;
        const bool dirty_now = Unsaved();
        SetPalette((ed.open && ed.previewing) ? ed.col : PaletteFor(cfg));
        if (page == PageDiag)         DrawDiagnostics(cfg, dirty_now, status);
        else if (page == PageOptions) DrawOptions(cfg, osel, dirty_now, status, opt_top);
        else                          DrawMain(cfg, sel, psel, dirty_now, status, l, r, have_sticks, preview_mode, main_top, cal_target);
        if (ed.open && !ed.previewing) {
            DrawEditor(ed);
        } else if (ed.open) {
            SetPalette(dz::DarkTheme);
            FillRect(0, ScreenH - 36, ScreenW, 36, ColPanel);
            TextCentered(ScreenW / 2, ScreenH - 28, "PREVIEW of the edited colours  -  press any button to return to the editor", ColText);
        }
        if (about_open) DrawAbout();
        if (reboot_open) DrawReboot(reboot_unsaved);
        if (cal.open) DrawCalibrate(cal, l, r, frame_ns);
        framebufferEnd(&fb);
    }

    if (g_dz_connected) serviceClose(&g_dz);

    framebufferClose(&fb);
    if (pm_ok) pmdmntExit();
    return 0;
}
