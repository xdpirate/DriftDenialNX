// The deadzone math. Header-only, no Switch dependencies.
#pragma once

#include <cmath>
#include <cstdint>

namespace dz {

constexpr float StickMax = 32767.0f;  // HID analog stick range is +-32767

// Radial (circular) deadzone applied in place to one stick.
//
//   percent  : 0 disables the filter; otherwise the deadzone radius in % of full travel.
//   rescale  : true  -> output magnitude is remapped so [deadzone..max] becomes [0..max]
//                       (smooth: no jump when leaving the deadzone)
//              false -> plain cut-off: inside = 0, outside = unchanged
//
// Radial rather than per-axis so diagonal movement keeps its direction.
inline void ApplyDeadzone(int32_t &x, int32_t &y, int percent, bool rescale) {
    if (percent <= 0) return;

    const float fx = static_cast<float>(x);
    const float fy = static_cast<float>(y);
    const float mag = std::sqrt(fx * fx + fy * fy);
    const float dead = StickMax * static_cast<float>(percent) / 100.0f;

    if (mag <= dead) {
        x = 0;
        y = 0;
        return;
    }
    if (!rescale) return;

    float out = (mag - dead) / (StickMax - dead) * StickMax;
    if (out > StickMax) out = StickMax;  // stick corners can report > 32767
    const float k = out / mag;
    x = static_cast<int32_t>(std::lround(fx * k));
    y = static_cast<int32_t>(std::lround(fy * k));
}

// Saturation point ("max zone"): how far the stick must be pushed before it reads full deflection.
// Applied AFTER the deadzone, to the magnitude that is left (radial, direction preserved).
//   percent : 100 = off (no change); 50 = half travel already reads 100 %; 0 = any movement reads 100 %.
// A stick that is exactly centered (e.g. swallowed by the deadzone) stays centered.
inline void ApplySaturation(int32_t &x, int32_t &y, int percent) {
    if (percent >= 100) return;

    const float fx = static_cast<float>(x);
    const float fy = static_cast<float>(y);
    const float mag = std::sqrt(fx * fx + fy * fy);
    if (mag <= 0.0f) return;

    const float sat = StickMax * static_cast<float>(percent < 0 ? 0 : percent) / 100.0f;
    float out = (sat <= 0.0f) ? StickMax : mag / sat * StickMax;
    if (out > StickMax) out = StickMax;
    const float k = out / mag;
    x = static_cast<int32_t>(std::lround(fx * k));
    y = static_cast<int32_t>(std::lround(fy * k));
}

// Negative deadzone (anti-deadzone): the opposite of a deadzone, for games that have a deadzone of their
// own. Once the stick is moved at all, the output starts at `percent` of full travel instead of 0, and
// rises linearly from there to full: out = percent + mag * (1 - percent). Applied LAST (after deadzone,
// smooth edge and saturation point) so it compensates for the game's deadzone and never inflates drift
// that the deadzone already removed. A centered stick stays centered. 0 = off.
inline void ApplyNegativeDeadzone(int32_t &x, int32_t &y, int percent) {
    if (percent <= 0) return;

    const float fx = static_cast<float>(x);
    const float fy = static_cast<float>(y);
    const float mag = std::sqrt(fx * fx + fy * fy);
    if (mag <= 0.0f) return;

    const float a = static_cast<float>(percent > 90 ? 90 : percent) / 100.0f;
    float out = StickMax * a + mag * (1.0f - a);
    if (out > StickMax) out = StickMax;
    const float k = out / mag;
    x = static_cast<int32_t>(std::lround(fx * k));
    y = static_cast<int32_t>(std::lround(fy * k));
}

// Response curve: reshapes how the stick's travel maps to output, without moving either end (centre stays 0,
// full stays full). With m = distance from centre as a fraction of full travel (0..1): out = m ^ gamma.
//   percent > 0 : gamma > 1, a softer centre (small pushes give less output, finer control)
//   percent < 0 : gamma < 1, a more sensitive centre (small pushes give more output)
//   percent = 0 : straight line (off)
// gamma runs from 1 to 3 at +100 and from 1 to 1/3 at -100, so +x and -x are exact opposites.
inline float CurveGamma(int percent) {
    if (percent > 100) percent = 100;
    if (percent < -100) percent = -100;
    const float t = static_cast<float>(percent < 0 ? -percent : percent) / 100.0f;
    const float g = 1.0f + 2.0f * t;
    return percent >= 0 ? g : 1.0f / g;
}

// m in 0..1 -> 0..1 (shared by the filter and the app's curve graph).
inline float CurveOut(float m, int percent) {
    if (percent == 0 || m <= 0.0f) return m < 0.0f ? 0.0f : m;
    if (m >= 1.0f) return 1.0f;
    return std::pow(m, CurveGamma(percent));
}

// Curve and negative deadzone in one step, so a tiny curved value is never rounded to 0 before the negative
// deadzone sees it (a moved stick must always produce at least the negative deadzone value).
inline void ApplyOutputShape(int32_t &x, int32_t &y, int curve, int negative) {
    if (curve == 0 && negative <= 0) return;

    const float fx = static_cast<float>(x);
    const float fy = static_cast<float>(y);
    const float mag = std::sqrt(fx * fx + fy * fy);
    if (mag <= 0.0f) return;

    float m = mag / StickMax;
    if (m > 1.0f) m = 1.0f;
    const float a = static_cast<float>(negative < 0 ? 0 : (negative > 90 ? 90 : negative)) / 100.0f;
    const float out = StickMax * (a + (1.0f - a) * CurveOut(m, curve));
    const float k = out / mag;
    x = static_cast<int32_t>(std::lround(fx * k));
    y = static_cast<int32_t>(std::lround(fy * k));
}

inline void ApplyCurve(int32_t &x, int32_t &y, int percent) { ApplyOutputShape(x, y, percent, 0); }

// Axis snap: after everything else, the stick's direction is snapped to a fixed set of directions while its
// distance from the centre is kept. Modes: 0 = none, 1 = principal (8 directions: N NE E SE S SW W NW),
// 2 = cardinal (N E S W), 3 = intercardinal (NE SE SW NW). A centred stick stays centred.
constexpr int SnapNone = 0, SnapPrincipal = 1, SnapCardinal = 2, SnapIntercardinal = 3, SnapModeCount = 4;

inline void ApplyAxisSnap(int32_t &x, int32_t &y, int mode) {
    if (mode <= SnapNone || mode >= SnapModeCount) return;
    const float fx = static_cast<float>(x), fy = static_cast<float>(y);
    const float mag = std::sqrt(fx * fx + fy * fy);
    if (mag <= 0.0f) return;
    // Unit vectors of the eight directions, counter-clockwise from east (index k = k * 45 degrees).
    static const float dx[8] = {1.0f, 0.70710678f, 0.0f, -0.70710678f, -1.0f, -0.70710678f, 0.0f, 0.70710678f};
    static const float dy[8] = {0.0f, 0.70710678f, 1.0f, 0.70710678f, 0.0f, -0.70710678f, -1.0f, -0.70710678f};
    const float a = std::atan2(fy, fx);   // -pi..pi
    constexpr float Pi = 3.14159265358979f;
    int k;
    if (mode == SnapPrincipal)        k = static_cast<int>(std::lround(a / (Pi / 4.0f)));
    else if (mode == SnapCardinal)    k = 2 * static_cast<int>(std::lround(a / (Pi / 2.0f)));
    else                              k = 2 * static_cast<int>(std::floor(a / (Pi / 2.0f))) + 1;
    k = ((k % 8) + 8) % 8;
    x = static_cast<int32_t>(std::lround(dx[k] * mag));
    y = static_cast<int32_t>(std::lround(dy[k] * mag));
}

// The whole per-stick pipeline, in order: deadzone -> (smooth edge) -> saturation point -> response curve -> negative deadzone -> axis snap.
// Shared by the sysmodule and the app's "what games see" preview so they can never disagree.
inline void FilterStick(int32_t &x, int32_t &y, int deadzone, bool rescale, int saturation, int curve, int negative, int snap = 0) {
    ApplyDeadzone(x, y, deadzone, rescale);
    ApplySaturation(x, y, saturation);
    ApplyOutputShape(x, y, curve, negative);
    ApplyAxisSnap(x, y, snap);
}

}  // namespace dz
