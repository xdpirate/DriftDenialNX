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

// The whole per-stick pipeline, in order: deadzone -> (smooth edge) -> saturation point -> negative deadzone.
// Shared by the sysmodule and the app's "what games see" preview so they can never disagree.
inline void FilterStick(int32_t &x, int32_t &y, int deadzone, bool rescale, int saturation, int negative) {
    ApplyDeadzone(x, y, deadzone, rescale);
    ApplySaturation(x, y, saturation);
    ApplyNegativeDeadzone(x, y, negative);
}

}  // namespace dz
