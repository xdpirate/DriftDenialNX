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

}  // namespace dz
