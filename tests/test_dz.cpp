// Host-side tests: g++ -std=c++17 -I../common test_dz.cpp -o test_dz && ./test_dz
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <initializer_list>
#include "dz_config.hpp"
#include "dz_filter.hpp"
#include "dz_calibrate.hpp"
#include "dz_profile.hpp"

static int mag(int32_t x, int32_t y) { return (int)std::lround(std::sqrt((double)x * x + (double)y * y)); }

int main() {
    // Disabled filter leaves input alone.
    { int32_t x = 300, y = -200; dz::ApplyDeadzone(x, y, 0, true); assert(x == 300 && y == -200); }

    // 3% of 32767 = 983. Typical drift is swallowed entirely.
    { int32_t x = 600, y = 500; dz::ApplyDeadzone(x, y, 3, true); assert(x == 0 && y == 0); }
    { int32_t x = 600, y = 500; dz::ApplyDeadzone(x, y, 3, false); assert(x == 0 && y == 0); }

    // Exactly at the edge -> 0; just outside -> small, no jump (rescale).
    { int32_t x = 983, y = 0; dz::ApplyDeadzone(x, y, 3, true); assert(x == 0); }
    { int32_t x = 1100, y = 0; dz::ApplyDeadzone(x, y, 3, true); assert(x > 0 && x < 200); }

    // Without rescale there IS a jump: value passes through unchanged.
    { int32_t x = 1100, y = 0; dz::ApplyDeadzone(x, y, 3, false); assert(x == 1100); }

    // Full deflection stays full deflection, any deadzone, any direction.
    for (int p = 1; p <= 50; p++) {
        int32_t x = 32767, y = 0; dz::ApplyDeadzone(x, y, p, true); assert(x == 32767 && y == 0);
        x = -32767; y = 0; dz::ApplyDeadzone(x, y, p, true); assert(x == -32767);
        x = 0; y = -32767; dz::ApplyDeadzone(x, y, p, true); assert(y == -32767);
    }

    // Corner readings above 32767 magnitude are clamped back into the circle.
    { int32_t x = 32767, y = 32767; dz::ApplyDeadzone(x, y, 10, true); assert(mag(x, y) <= 32768); }

    // Direction preserved on a diagonal (ratio within rounding).
    { int32_t x = 20000, y = 10000; dz::ApplyDeadzone(x, y, 10, true);
      assert(std::abs(x - 2 * y) <= 2); assert(x > 0 && y > 0); }

    // Output is monotonic in input magnitude.
    { int prev = -1; for (int v = 0; v <= 32767; v += 37) { int32_t x = v, y = 0; dz::ApplyDeadzone(x, y, 7, true); assert(x >= prev); prev = x; } }

    // Config round trip + clamping + junk tolerance.
    { dz::Config c; c.pad[dz::PadHandheld].left = 7; c.pad[dz::PadHandheld].right = 3; c.pad[0].left = 12; c.pad[7].right = 50;
      c.pad[0].rescale_left = false; c.pad[1].rescale_right = false; c.logging = true;
      char buf[4096]; size_t n = dz::FormatConfig(buf, sizeof buf, c);
      dz::Config d; dz::ParseConfig(buf, n, d);
      assert(d.pad[dz::PadHandheld].left == 7 && d.pad[dz::PadHandheld].right == 3);
      assert(d.pad[0].left == 12 && d.pad[0].right == 0 && d.pad[7].right == 50 && d.pad[3].left == 0);
      assert(!d.pad[0].rescale_left && d.pad[0].rescale_right && d.pad[1].rescale_left && !d.pad[1].rescale_right && d.pad[dz::PadHandheld].rescale_left && d.logging); }
    { const char *t = "[deadzone]\r\nhandheld_left = 99\r\nhandheld_right=-4\r\np2_left=5\r\np9_left=5\r\n; comment\r\nrescale=0\r\nbogus\r\nfoo=bar\r\n";
      dz::Config d; dz::ParseConfig(t, strlen(t), d);
      assert(d.pad[dz::PadHandheld].left == 50 && d.pad[dz::PadHandheld].right == 0 && !d.pad[0].rescale_left && !d.pad[0].rescale_right && !d.pad[dz::PadHandheld].rescale_left && d.pad[1].left == 5 && !d.logging); }
    { dz::Config d; d.pad[2].left = 5; dz::ParseConfig("", 0, d); assert(d.pad[2].left == 5); }  // absent keys keep value
    { dz::Config c; for (int i = 0; i < dz::PadCount; i++) { c.pad[i].left = 50; c.pad[i].right = 50; c.pad[i].sat_left = 100; c.pad[i].sat_right = 100; c.pad[i].neg_left = 90; c.pad[i].neg_right = 90; }
      char buf[4096]; size_t n = dz::FormatConfig(buf, sizeof buf, c);
      // The sysmodule reads the file through a 4 KB buffer: every filter key must sit before the
      // (app-only) [theme] section, and that section must come last.
      const char *th = strstr(buf, "[theme]"); assert(th != nullptr && static_cast<size_t>(th - buf) < 4000);
      assert(strstr(th + 1, "[") == nullptr && strstr(th, "[deadzone]") == nullptr);
      assert(n < 3200);
      dz::Config d; dz::ParseConfig(buf, n, d); for (int i = 0; i < dz::PadCount; i++) assert(d.pad[i].left == 50 && d.pad[i].right == 50); }
    { dz::Config d; char buf[64]; size_t n = dz::FormatConfig(buf, sizeof buf, d); assert(n < sizeof buf); }  // tiny buffer is safe

    // Axis snap.
    {
        int32_t x, y;
        x = 20000; y = 3000;   dz::ApplyAxisSnap(x, y, dz::SnapCardinal); assert(y == 0 && x > 20000);
    }
    {
        int32_t x = 20000, y = 20000; dz::ApplyAxisSnap(x, y, dz::SnapCardinal); assert((x == 0 || y == 0) && (x != 0 || y != 0)); // 45 degrees goes to one axis
        x = 10000; y = 12000; dz::ApplyAxisSnap(x, y, dz::SnapPrincipal); assert(x == y && x > 0);                                  // diagonal
        x = 10000; y = 2000;  dz::ApplyAxisSnap(x, y, dz::SnapPrincipal); assert(y == 0 && x > 10000);
        x = 20000; y = 3000;  dz::ApplyAxisSnap(x, y, dz::SnapIntercardinal); assert(x == y && x > 0);
        x = -3000; y = -20000; dz::ApplyAxisSnap(x, y, dz::SnapIntercardinal); assert(x < 0 && y < 0 && x == y);
        x = 0; y = -9000; dz::ApplyAxisSnap(x, y, dz::SnapCardinal); assert(x == 0 && y == -9000);                              // magnitude kept
        x = 0; y = 0; dz::ApplyAxisSnap(x, y, dz::SnapPrincipal); assert(x == 0 && y == 0);
        x = 1234; y = 4321; dz::ApplyAxisSnap(x, y, dz::SnapNone); assert(x == 1234 && y == 4321);
        // magnitude is preserved
        x = 12000; y = 5000; dz::ApplyAxisSnap(x, y, dz::SnapPrincipal);
        const double m = std::sqrt(double(x) * x + double(y) * y); assert(std::fabs(m - 13000.0) < 2.0);
        // config round trip
        dz::Config c; c.pad[2].snap_left = 3; c.pad[8].snap_right = 1; c.pad[0].snap_left = 99;
        char b[dz::ConfigBufMax]; const size_t bn = dz::FormatConfig(b, sizeof b, c);
        dz::Config r; dz::ParseConfig(b, bn, r);
        assert(r.pad[2].snap_left == 3 && r.pad[8].snap_right == 1 && r.pad[0].snap_left == 3 && r.pad[1].snap_left == 0);   // 99 clamps to 3
        assert(bn < 4000 && strstr(b, "[theme]") != nullptr);
        printf("config size %zu bytes, theme section at %zu\n", bn, static_cast<size_t>(strstr(b, "[theme]") - b));
        // a full config must fit the sysmodule's read buffer with room to spare
        dz::Config big; for (int i = 0; i < dz::PadCount; i++) { big.pad[i].left = 50; big.pad[i].sat_left = 10; big.pad[i].curve_left = -100; big.pad[i].neg_left = 90; big.pad[i].snap_left = 3; big.pad[i].snap_right = 3; }
        const size_t bn2 = dz::FormatConfig(b, sizeof b, big); assert(bn2 < dz::ConfigBufMax / 2);
        // snap is part of the profile comparison
        dz::Config a2, b2; assert(dz::SamePads(a2, b2)); b2.pad[4].snap_right = 2; assert(!dz::SamePads(a2, b2));
        // FilterStick applies snap last
        x = 9000; y = 1500; dz::FilterStick(x, y, 0, true, 100, 0, 0, dz::SnapCardinal); assert(y == 0);
    }
    // Font option round trip (default monospace).
    { dz::Config d; assert(!d.variable_font);
      dz::Config v; v.variable_font = true; char fb[4096]; size_t fn = dz::FormatConfig(fb, sizeof fb, v);
      dz::Config r; dz::ParseConfig(fb, fn, r); assert(r.variable_font);
      fn = dz::FormatConfig(fb, sizeof fb, d); dz::Config r2; r2.variable_font = true; dz::ParseConfig(fb, fn, r2); assert(!r2.variable_font); }
    // Defaults: dark theme, custom colors start as the dark palette.
    { dz::Config d; assert(d.theme == dz::ThemeDark); for (int k = 0; k < dz::ThemeColorCount; k++) assert(d.custom[k] == dz::DarkTheme[k]); }

    // Theme round trip.
    { dz::Config c; c.theme = dz::ThemeCustom; c.custom[dz::ColorBg] = 0xFF0000; c.custom[dz::ColorAccent] = 0x00ff7f; c.custom[dz::ColorField] = 0x000001;
      char buf[4096]; size_t n = dz::FormatConfig(buf, sizeof buf, c);
      dz::Config d; dz::ParseConfig(buf, n, d);
      assert(d.theme == dz::ThemeCustom && d.custom[dz::ColorBg] == 0xFF0000 && d.custom[dz::ColorAccent] == 0x00FF7F && d.custom[dz::ColorField] == 1);
      assert(d.custom[dz::ColorText] == dz::DarkTheme[dz::ColorText]);
      c.theme = dz::ThemeLight; n = dz::FormatConfig(buf, sizeof buf, c); dz::ParseConfig(buf, n, d); assert(d.theme == dz::ThemeLight); }

    // Hex parsing: '#', 3 digits, case, whitespace; junk is rejected and keeps the old value.
    { uint32_t v = 7;
      assert(dz::ParseHexColor("ff0000", v) && v == 0xFF0000);
      assert(dz::ParseHexColor(" #1A2b3C \r", v) && v == 0x1A2B3C);
      assert(dz::ParseHexColor("f80", v) && v == 0xFF8800);
      v = 7;
      assert(!dz::ParseHexColor("ff00", v) && !dz::ParseHexColor("ff00000", v) && !dz::ParseHexColor("gg0000", v) && !dz::ParseHexColor("", v) && !dz::ParseHexColor("ff0000x", v));
      assert(v == 7); }
    { const char *t = "[theme]\ntheme=Custom\ncolor_bg=zzz\ncolor_text=#abc\ncolor_nonsense=ffffff\ncolor_dim=12345\n";
      dz::Config d; dz::ParseConfig(t, strlen(t), d);
      assert(d.theme == dz::ThemeCustom && d.custom[dz::ColorBg] == dz::DarkTheme[dz::ColorBg] && d.custom[dz::ColorText] == 0xAABBCC && d.custom[dz::ColorDim] == dz::DarkTheme[dz::ColorDim]); }
    { const char *t = "theme=banana\n"; dz::Config d; d.theme = dz::ThemeLight; dz::ParseConfig(t, strlen(t), d); assert(d.theme == dz::ThemeLight); }

    // An old (v1.0.0) config without a [theme] section loads as the dark theme.
    { const char *t = "[general]\nrescale=1\nlogging=0\n[deadzone]\np1_left=4\n"; dz::Config d; dz::ParseConfig(t, strlen(t), d); assert(d.theme == dz::ThemeDark && d.pad[0].left == 4); }

    // A file cut off at the sysmodule's 4 KB read still yields every filter setting (worst case: all keys set).
    { dz::Config c; for (int i = 0; i < dz::PadCount; i++) { c.pad[i].left = 33; c.pad[i].right = 44; c.pad[i].sat_left = 11; c.pad[i].sat_right = 22; c.pad[i].neg_left = 55; c.pad[i].neg_right = 66; c.pad[i].curve_left = -77; c.pad[i].curve_right = 88; c.pad[i].rescale_left = (i % 2 == 0); c.pad[i].rescale_right = (i % 3 == 0); } c.theme = dz::ThemeCustom;
      char buf[4096]; size_t n = dz::FormatConfig(buf, sizeof buf, c);
      dz::Config d; dz::ParseConfig(buf, n < 4095 ? n : 4095, d);
      for (int i = 0; i < dz::PadCount; i++) assert(d.pad[i].left == 33 && d.pad[i].right == 44 && d.pad[i].sat_left == 11 && d.pad[i].sat_right == 22 && d.pad[i].neg_left == 55 && d.pad[i].neg_right == 66 && d.pad[i].curve_left == -77 && d.pad[i].curve_right == 88 && d.pad[i].rescale_left == (i % 2 == 0) && d.pad[i].rescale_right == (i % 3 == 0)); }

    // Response curve.
    { int32_t x = 600, y = -800; dz::ApplyCurve(x, y, 0); assert(x == 600 && y == -800); }                         // off
    { int32_t x = 0, y = 0; dz::ApplyCurve(x, y, 80); assert(x == 0 && y == 0); dz::ApplyCurve(x, y, -80); assert(x == 0 && y == 0); }
    { int32_t x = 32767, y = 0; dz::ApplyCurve(x, y, 100); assert(x == 32767); x = 32767; dz::ApplyCurve(x, y, -100); assert(x == 32767); }  // full stays full
    { int32_t x = 16384, y = 0; dz::ApplyCurve(x, y, 100); assert(std::abs(x - 4096) <= 3); }                     // half push -> 0.5^3 = 12.5 %
    { int32_t x = 16384, y = 0; dz::ApplyCurve(x, y, -100); assert(std::abs(x - 26008) <= 5); }                   // half push -> 0.5^(1/3) = 79.4 %
    { int32_t x = 16384, y = 0; dz::ApplyCurve(x, y, 25); assert(std::abs(x - 11585) <= 4); }                     // gamma 1.5: 0.5^1.5 = 35.4 %
    { assert(std::fabs(dz::CurveGamma(50) * dz::CurveGamma(-50) - 1.0f) < 1e-5f); }                               // +x and -x are opposites
    { int32_t x = 15000, y = -20000; dz::ApplyCurve(x, y, 60); assert(x > 0 && y < 0 && std::abs(x * 4 + y * 3) <= 8); }   // direction kept
    { int32_t x = 20000, y = 20000; dz::ApplyCurve(x, y, -100); assert(mag(x, y) <= 32768); }                     // stays in range
    { for (int c : {-100, -40, 40, 100}) { int prev = -1; for (int v = 0; v <= 32767; v += 37) { int32_t x = v, y = 0; dz::ApplyCurve(x, y, c); assert(x >= prev); prev = x; } } }
    // Order: the curve works on what is left after deadzone + saturation; the negative deadzone comes after it.
    { int32_t x = 1100, y = 0; dz::FilterStick(x, y, 3, true, 100, 100, 40); assert(x > static_cast<int32_t>(0.4f * 32767) - 5 && x < static_cast<int32_t>(0.45f * 32767)); }   // curve leaves the start at 40 %
    { int32_t x = 32767, y = 0; dz::FilterStick(x, y, 10, true, 70, -100, 40); assert(x == 32767); }
    { int32_t x = 600, y = 500; dz::FilterStick(x, y, 3, true, 100, 100, 40); assert(x == 0 && y == 0); }
    { assert(dz::ClampCurve(-250) == -100 && dz::ClampCurve(250) == 100 && dz::ClampCurve(-7) == -7); }
    { const char *t = "[deadzone]\np1_curve_left=-45\np1_curve_right=+30\np2_curve_left=500\n"; dz::Config d; dz::ParseConfig(t, strlen(t), d);
      assert(d.pad[0].curve_left == -45 && d.pad[0].curve_right == 30 && d.pad[1].curve_left == 100 && d.pad[1].curve_right == 0 && d.pad[2].curve_left == 0); }

    // Negative deadzone.
    { int32_t x = 600, y = -800; dz::ApplyNegativeDeadzone(x, y, 0); assert(x == 600 && y == -800); }            // off
    { int32_t x = 0, y = 0; dz::ApplyNegativeDeadzone(x, y, 50); assert(x == 0 && y == 0); }                      // centered stays centered
    { int32_t x = 1, y = 0; dz::ApplyNegativeDeadzone(x, y, 20); assert(std::abs(x - 6554) <= 2 && y == 0); }     // tiny push starts at 20 %
    { int32_t x = 32767, y = 0; dz::ApplyNegativeDeadzone(x, y, 20); assert(x == 32767); }                        // full stays full
    { int32_t x = 16384, y = 0; dz::ApplyNegativeDeadzone(x, y, 20); assert(std::abs(x - 19660) <= 3); }          // 0.2 + 0.5 * 0.8 = 0.6
    { int32_t x = 3, y = -4; dz::ApplyNegativeDeadzone(x, y, 30); assert(x > 0 && y < 0 && std::abs(x * 4 + y * 3) <= 12); }   // direction kept
    { int32_t x = 5, y = 0; dz::ApplyNegativeDeadzone(x, y, 100); assert(std::abs(x - static_cast<int32_t>(0.9f * 32767)) <= 40); }  // clamped to 90 %
    { int32_t x = 32767, y = 32767; dz::ApplyNegativeDeadzone(x, y, 30); assert(mag(x, y) <= 32768); }          // corners stay in range
    { int prev = -1; for (int v = 0; v <= 32767; v += 41) { int32_t x = v, y = 0; dz::ApplyNegativeDeadzone(x, y, 25); assert(x >= prev); prev = x; } }
    // Order: the deadzone still swallows drift first; the negative deadzone only lifts what survives it.
    { int32_t x = 600, y = 500; dz::FilterStick(x, y, 3, true, 100, 0, 40); assert(x == 0 && y == 0); }
    { int32_t x = 1100, y = 0; dz::FilterStick(x, y, 3, true, 100, 0, 40); assert(x > static_cast<int32_t>(0.4f * 32767) - 5); }     // just past the deadzone -> ~40 %
    { int32_t x = 32767, y = 0; dz::FilterStick(x, y, 10, true, 70, 0, 40); assert(x == 32767); }                      // saturation still reaches full
    { int32_t x = static_cast<int32_t>(32767 * 0.7 * 0.9 + 32767 * 0.1), y = 0; dz::FilterStick(x, y, 10, true, 70, 0, 40); assert(x >= 32767 - 4); }
    { dz::Config d; for (int i = 0; i < dz::PadCount; i++) assert(d.pad[i].neg_left == 0 && d.pad[i].neg_right == 0 && d.pad[i].rescale_left && d.pad[i].rescale_right); }
    { const char *t = "[general]\nrescale=0\n[deadzone]\np1_rescale=1\np3_negative_left=95\np3_negative_right=-3\n"; dz::Config d; dz::ParseConfig(t, strlen(t), d);
      assert(d.pad[0].rescale_left && d.pad[0].rescale_right && !d.pad[1].rescale_left && !d.pad[dz::PadHandheld].rescale_right && d.pad[2].neg_left == 90 && d.pad[2].neg_right == 0); }   // v1.2.0 global / v1.2.1 per-pad rescale migrate
    { const char *t = "[deadzone]\np2_rescale=0\np2_rescale_right=1\np4_rescale_left=0\n"; dz::Config d; dz::ParseConfig(t, strlen(t), d);
      assert(!d.pad[1].rescale_left && d.pad[1].rescale_right && !d.pad[3].rescale_left && d.pad[3].rescale_right && d.pad[0].rescale_left); }   // per-stick keys override   // v1.2.0 global rescale migrates; per-pad overrides

    // Saturation point.
    { int32_t x = 600, y = -800; dz::ApplySaturation(x, y, 100); assert(x == 600 && y == -800); }   // off
    { int32_t x = 0, y = 0; dz::ApplySaturation(x, y, 0); assert(x == 0 && y == 0); }              // centered stays centered
    { int32_t x = 16384, y = 0; dz::ApplySaturation(x, y, 50); assert(std::abs(x - 32767) <= 2 && y == 0); }  // half travel -> full
    { int32_t x = 8192, y = 0; dz::ApplySaturation(x, y, 50); assert(std::abs(x - 16384) <= 2); }  // linear below the point
    { int32_t x = 30000, y = 0; dz::ApplySaturation(x, y, 50); assert(x == 32767); }                // clamps at full
    { int32_t x = 3, y = -4; dz::ApplySaturation(x, y, 0); assert(std::abs(mag(x, y) - 32767) <= 2 && x > 0 && y < 0 && std::abs(x * 4 + y * 3) <= 8); }  // 0% pegs, direction kept
    { int32_t x = 20000, y = 10000; dz::ApplySaturation(x, y, 60); assert(std::abs(x - 2 * y) <= 3); }
    { int prev = -1; for (int v = 0; v <= 32767; v += 41) { int32_t x = v, y = 0; dz::ApplySaturation(x, y, 35); assert(x >= prev); prev = x; } }
    // After the deadzone: drift inside the deadzone must stay centered even at saturation 0.
    { int32_t x = 600, y = 500; dz::ApplyDeadzone(x, y, 3, true); dz::ApplySaturation(x, y, 0); assert(x == 0 && y == 0); }
    // Deadzone 10% then saturation 50%: with rescale the point sits at 10% + 45% of travel.
    { int32_t x = static_cast<int32_t>(32767 * 0.55), y = 0; dz::ApplyDeadzone(x, y, 10, true); dz::ApplySaturation(x, y, 50); assert(std::abs(x - 32767) <= 4); }

    // Saturation config: default, round trip, clamping, old files.
    { dz::Config d; for (int i = 0; i < dz::PadCount; i++) assert(d.pad[i].sat_left == 100 && d.pad[i].sat_right == 100); }
    { dz::Config c; c.pad[0].sat_left = 0; c.pad[0].sat_right = 61; c.pad[dz::PadHandheld].sat_left = 73; c.pad[3].sat_right = 100;
      char buf[4096]; size_t n = dz::FormatConfig(buf, sizeof buf, c);
      dz::Config d; dz::ParseConfig(buf, n, d);
      assert(d.pad[0].sat_left == 0 && d.pad[0].sat_right == 61 && d.pad[dz::PadHandheld].sat_left == 73 && d.pad[dz::PadHandheld].sat_right == 100);
      assert(d.pad[3].sat_right == 100 && d.pad[5].sat_left == 100 && d.pad[5].sat_right == 100); }
    { const char *t = "p1_saturation_left=250\np2_saturation_left=-5\np3_saturation_right=abc\np4_saturation_right=40\n"; dz::Config d; dz::ParseConfig(t, strlen(t), d);
      assert(d.pad[0].sat_left == 100 && d.pad[1].sat_left == 0 && d.pad[2].sat_right == 0 && d.pad[3].sat_right == 40 && d.pad[3].sat_left == 100); }
    { const char *t = "[deadzone]\np1_left=4\np1_right=2\n"; dz::Config d; dz::ParseConfig(t, strlen(t), d); assert(d.pad[0].sat_left == 100 && d.pad[0].sat_right == 100); }  // v1.0.1 file

    // Calibration suggestions.
    { bool cl = true;
      assert(!dz::DriftExceedsHalf(0.5f) && dz::DriftExceedsHalf(0.51f));
      assert(dz::SuggestDeadzone(0.6f, &cl) == 50 && cl);             // drift above half the range: capped at 50
      assert(dz::SuggestDeadzone(0.0f, &cl) == 0 && !cl);              // no drift: no deadzone
      assert(dz::SuggestDeadzone(0.0004f) == 0);                      // 0.04 %: still counts as none
      assert(dz::SuggestDeadzone(0.001f) == 3);                       // 0.1 % .. 2 %: flat 3
      assert(dz::SuggestDeadzone(0.0132f) == 3);
      assert(dz::SuggestDeadzone(0.02f) == 3);
      assert(dz::SuggestDeadzone(0.0205f) == 5);                      // above 2 %: rounded drift + 3 (2.05 -> 2)
      assert(dz::SuggestDeadzone(0.024f) == 5);
      assert(dz::SuggestDeadzone(0.026f) == 6);                       // 2.6 -> 3
      assert(dz::SuggestDeadzone(0.047f) == 8);                       // 4.7 -> 5
      assert(dz::SuggestDeadzone(0.47f, &cl) == 50 && !cl);           // 47 + 3 = 50 still fits
      assert(dz::SuggestDeadzone(0.48f, &cl) == 50 && cl);            // 48 + 3 = 51: clamped, flagged
      assert(dz::SuggestDeadzone(0.6f, &cl) == 50 && cl); }
    { int s = -1;
      assert(dz::SuggestSaturation(1.0f, 5, true, s) && s == 100);
      assert(dz::SuggestSaturation(1.2f, 5, true, s) && s == 100);    // diagonals can exceed 1.0
      assert(dz::SuggestSaturation(0.93f, 5, true, s) && s == 92);    // (0.93-0.05)/0.95 = 92.6 % -> 92
      assert(dz::SuggestSaturation(0.8f, 0, false, s) && s == 80);    // smooth edge off: raw travel
      assert(dz::SuggestSaturation(0.99f, 0, true, s) && s == 100);   // within 2 % of full: leave it alone
      assert(!dz::SuggestSaturation(0.30f, 28, true, s));            // barely out of the deadzone: no advice
      // The suggestion really makes the weakest direction read full through the actual filter.
      for (float reach : {0.78f, 0.85f, 0.93f}) for (int d : {3, 8, 15}) for (bool rs : {true, false}) {
          int sat; if (!dz::SuggestSaturation(reach, d, rs, sat)) continue;
          int32_t x = static_cast<int32_t>(reach * dz::StickMax), y = 0;
          dz::ApplyDeadzone(x, y, d, rs); dz::ApplySaturation(x, y, sat);
          assert(x >= static_cast<int32_t>(0.985f * dz::StickMax)); } }
    { assert(dz::StickFraction(0, 0) == 0.0f); assert(std::fabs(dz::StickFraction(32767, 0) - 1.0f) < 1e-4f);
      assert(dz::CalSector(32767, 0) == dz::CalSectors / 2);          // pointing right
      assert(dz::CalSector(0, 32767) == dz::CalSectors * 3 / 4);      // up
      assert(dz::CalSector(-32767, 1) == dz::CalSectors - 1);         // left (just above the seam)
      assert(dz::CalSector(-32767, -1) == 0);                         // left (just below the seam)
      int seen[dz::CalSectors] = {};
      for (int deg = 0; deg < 360; deg++) { const double a = deg * 3.14159265358979 / 180.0;
          int k = dz::CalSector((int32_t)(30000 * std::cos(a)), (int32_t)(30000 * std::sin(a))); assert(k >= 0 && k < dz::CalSectors); seen[k]++; }
      for (int k = 0; k < dz::CalSectors; k++) assert(seen[k] > 15); }   // a full circle reaches every sector

    // ---- Per-game profiles ----
    { char p[128]; dz::ProfilePath(p, sizeof p, 0x0100ABCD12345000ULL); assert(strcmp(p, "sdmc:/config/DriftDenialNX/games/0100abcd12345000.ini") == 0); }
    { uint64_t id = 0; assert(dz::ParseProfileFileName("0100ABCD12345000.ini", id) && id == 0x0100ABCD12345000ULL);
      assert(dz::ParseProfileFileName("0100abcd12345000.ini", id) && id == 0x0100ABCD12345000ULL);
      assert(!dz::ParseProfileFileName("0100abcd12345000.tmp", id) && !dz::ParseProfileFileName("0100abcd1234500.ini", id) &&
             !dz::ParseProfileFileName("0100abcd1234500g.ini", id) && !dz::ParseProfileFileName("config.ini", id) && !dz::ParseProfileFileName("", id)); }
    { char o[64]; int q;
      q = dz::AsciiName("Pok\xC3\xA9mon\xE2\x84\xA2 Violet", o, sizeof o); assert(strcmp(o, "Pokemon Violet") == 0 && q == 0);
      q = dz::AsciiName("  Zelda:   Tears\xE2\x80\x99 of  the \xE2\x80\x9CKingdom\xE2\x80\x9D  ", o, sizeof o); assert(strcmp(o, "Zelda: Tears' of the \"Kingdom\"") == 0);
      q = dz::AsciiName("\xE3\x82\xBC\xE3\x83\xAB\xE3\x83\x80", o, sizeof o); assert(strcmp(o, "???") == 0 && q == 3);
      q = dz::AsciiName("A=B\r\n", o, sizeof o); assert(strcmp(o, "A-B") == 0);
      q = dz::AsciiName("", o, sizeof o); assert(strcmp(o, "Unknown game") == 0);
      q = dz::AsciiName("\xE2\x84\xA2", o, sizeof o); assert(strcmp(o, "Unknown game") == 0);
      q = dz::AsciiName("Br\xC3\xBCtal Legend \xC3\x9F \xC3\x86", o, sizeof o); assert(strcmp(o, "Brutal Legend ss AE") == 0);
      q = dz::AsciiName("bad \xC3 end \x80", o, sizeof o); assert(strcmp(o, "bad ? end ?") == 0 && q == 2);
      q = dz::CleanName("Pok\xC3\xA9mon\xE2\x84\xA2 \xE3\x82\xBC\xE3\x83\xAB\xE3\x83\x80 \xF0\x9F\x8E\xAE", o, sizeof o); assert(strcmp(o, "Pok\xC3\xA9mon \xE3\x82\xBC\xE3\x83\xAB\xE3\x83\x80 \xF0\x9F\x8E\xAE") == 0 && q == 0);
      q = dz::CleanName("a\xEE\x80\x80""b bad \xC3", o, sizeof o); assert(strcmp(o, "a?b bad ?") == 0);      // private use / broken UTF-8
      { char t4[5]; dz::CleanName("ab\xE3\x82\xBC", t4, sizeof t4); assert(strcmp(t4, "ab") == 0); }          // never cut a character in half
      assert(dz::CompareTitles("\xC3\x89" "clair", 2, "Zelda", 1) < 0);                                      // accented sorts as plain
      assert(dz::CompareTitles("\xE3\x82\xBC", 1, "Zelda", 2) > 0);                                         // other scripts after Latin
      char small[8]; dz::AsciiName("A very long game title", small, sizeof small); assert(strcmp(small, "A very") == 0); (void)q; }
    { dz::Config c; c.pad[0].left = 7; c.pad[0].curve_right = -33; c.pad[dz::PadHandheld].neg_left = 12; c.pad[3].rescale_right = false; c.theme = dz::ThemeLight; c.logging = true;
      char buf[dz::ProfileFileMax]; const size_t n = dz::FormatProfile(buf, sizeof buf, c, "Pok\xC3\xA9mon");
      assert(n == strlen(buf) && n < dz::ProfileFileMax);
      assert(strstr(buf, "name=Pok\xC3\xA9mon\n") != nullptr && strstr(buf, "[theme]") == nullptr && strstr(buf, "logging") == nullptr && strstr(buf, "theme=") == nullptr);
      dz::Config d; dz::ParseConfig(buf, n, d); assert(dz::SamePads(c, d) && d.theme == dz::ThemeDark && !d.logging);   // pads round trip, nothing else leaks
      char name[dz::ProfileNameMax]; dz::ParseProfileName(buf, n, name, sizeof name); assert(strcmp(name, "Pok\xC3\xA9mon") == 0);
      const char *t = "[profile]\r\n name = x\r\nname=  Tidy  Name \r\n"; dz::ParseProfileName(t, strlen(t), name, sizeof name); assert(strcmp(name, "Tidy Name") == 0);
      const char *u = "[deadzone]\np1_left=3\n"; dz::ParseProfileName(u, strlen(u), name, sizeof name); assert(name[0] == '\0');
      // The worst case profile (every value set) fits the 4 KB buffer the sysmodule reads with.
      dz::Config w; for (int i = 0; i < dz::PadCount; i++) { w.pad[i].left = 50; w.pad[i].right = 50; w.pad[i].sat_left = 11; w.pad[i].sat_right = 22; w.pad[i].neg_left = 90; w.pad[i].neg_right = 90; w.pad[i].curve_left = -100; w.pad[i].curve_right = -100; }
      char big[dz::ProfileFileMax]; const size_t bn = dz::FormatProfile(big, sizeof big, w, "A name that is quite long but still fits in the field, sixty-three chars!!");
      assert(bn < 2800); dz::Config e; dz::ParseConfig(big, bn, e); assert(dz::SamePads(w, e)); }
    { dz::Config a, b; assert(dz::SamePads(a, b)); b.pad[5].sat_right = 90; assert(!dz::SamePads(a, b)); b = a; b.logging = true; b.theme = dz::ThemeLight; assert(dz::SamePads(a, b));
      b.pad[2].rescale_left = false; assert(!dz::SamePads(a, b)); }
    { assert(dz::CompareTitles("abc", 1, "ABD", 2) < 0 && dz::CompareTitles("Zed", 1, "alpha", 2) > 0 && dz::CompareTitles("same", 5, "SAME", 9) < 0 && dz::CompareTitles("x", 3, "x", 3) == 0 && dz::CompareTitles("ab", 1, "abc", 2) < 0); }

    puts("all tests passed");
    return 0;
}
