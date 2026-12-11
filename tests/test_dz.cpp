// Host-side tests: g++ -std=c++17 -I../common test_dz.cpp -o test_dz && ./test_dz
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include "dz_config.hpp"
#include "dz_filter.hpp"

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
      c.rescale = false; c.logging = true;
      char buf[2048]; size_t n = dz::FormatConfig(buf, sizeof buf, c);
      dz::Config d; dz::ParseConfig(buf, n, d);
      assert(d.pad[dz::PadHandheld].left == 7 && d.pad[dz::PadHandheld].right == 3);
      assert(d.pad[0].left == 12 && d.pad[0].right == 0 && d.pad[7].right == 50 && d.pad[3].left == 0);
      assert(!d.rescale && d.logging); }
    { const char *t = "[deadzone]\r\nhandheld_left = 99\r\nhandheld_right=-4\r\np2_left=5\r\np9_left=5\r\n; comment\r\nrescale=0\r\nbogus\r\nfoo=bar\r\n";
      dz::Config d; dz::ParseConfig(t, strlen(t), d);
      assert(d.pad[dz::PadHandheld].left == 50 && d.pad[dz::PadHandheld].right == 0 && !d.rescale && d.pad[1].left == 5 && !d.logging); }
    { dz::Config d; d.pad[2].left = 5; dz::ParseConfig("", 0, d); assert(d.pad[2].left == 5); }  // absent keys keep value
    { dz::Config c; for (int i = 0; i < dz::PadCount; i++) { c.pad[i].left = 50; c.pad[i].right = 50; }
      char buf[2048]; size_t n = dz::FormatConfig(buf, sizeof buf, c);
      // The sysmodule reads the file through a 1 KB buffer: every deadzone key must sit before the
      // (app-only) [theme] section, and that section must come last.
      const char *th = strstr(buf, "[theme]"); assert(th != nullptr && static_cast<size_t>(th - buf) < 900);
      assert(strstr(th + 1, "[") == nullptr && strstr(th, "[deadzone]") == nullptr);
      assert(n < 1900);
      dz::Config d; dz::ParseConfig(buf, n, d); for (int i = 0; i < dz::PadCount; i++) assert(d.pad[i].left == 50 && d.pad[i].right == 50); }
    { dz::Config d; char buf[64]; size_t n = dz::FormatConfig(buf, sizeof buf, d); assert(n < sizeof buf); }  // tiny buffer is safe

    // Defaults: dark theme, custom colors start as the dark palette.
    { dz::Config d; assert(d.theme == dz::ThemeDark); for (int k = 0; k < dz::ThemeColorCount; k++) assert(d.custom[k] == dz::DarkTheme[k]); }

    // Theme round trip.
    { dz::Config c; c.theme = dz::ThemeCustom; c.custom[dz::ColorBg] = 0xFF0000; c.custom[dz::ColorAccent] = 0x00ff7f; c.custom[dz::ColorField] = 0x000001;
      char buf[2048]; size_t n = dz::FormatConfig(buf, sizeof buf, c);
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

    // A file cut off at 1 KB (sysmodule read) still yields all deadzones.
    { dz::Config c; for (int i = 0; i < dz::PadCount; i++) { c.pad[i].left = 33; c.pad[i].right = 44; } c.theme = dz::ThemeCustom;
      char buf[2048]; size_t n = dz::FormatConfig(buf, sizeof buf, c);
      dz::Config d; dz::ParseConfig(buf, n < 1023 ? n : 1023, d);
      for (int i = 0; i < dz::PadCount; i++) assert(d.pad[i].left == 33 && d.pad[i].right == 44); }

    puts("all tests passed");
    return 0;
}
