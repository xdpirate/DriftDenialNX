// Math behind the app's "Automatically calibrate": turning measurements into suggested settings.
// Shared with the host tests (tests/test_dz.cpp); the sysmodule does not use it.
#pragma once

#include <cmath>
#include <cstdint>

#include "dz_config.hpp"
#include "dz_filter.hpp"

namespace dz {

constexpr int   CalSectors       = 16;     // directions the range step tracks around the edge
constexpr float CalMarginPercent = 3.0f;   // added to the measured resting drift (percentage points of full travel); also the minimum deadzone suggested when there is any drift
constexpr float CalReachMin      = 0.70f;  // a direction counts as "reached" once the stick got this far out

// Distance from the center as a fraction of full travel (can be slightly above 1.0 on the diagonals).
inline float StickFraction(int32_t x, int32_t y) {
    const float fx = static_cast<float>(x), fy = static_cast<float>(y);
    return std::sqrt(fx * fx + fy * fy) / StickMax;
}

// Which of the CalSectors equal slices of the circle the stick is pointing at.
inline int CalSector(int32_t x, int32_t y) {
    const float pi = 3.14159265358979f;
    const float a = std::atan2(static_cast<float>(y), static_cast<float>(x));   // -pi .. pi
    int k = static_cast<int>((a + pi) / (2.0f * pi) * CalSectors);
    return k < 0 ? 0 : (k >= CalSectors ? CalSectors - 1 : k);
}

// Deadzone (percent) for the measured resting drift (fraction of full travel):
//   no drift (under 0.05 %)   -> 0, no deadzone needed
//   up to and including 2 %   -> 3, a flat minimum
//   above 2 %                 -> the drift rounded to a whole percent, plus CalMarginPercent
// kept within the range the app allows. `clamped` is set when the drift is too large for the maximum.
// True when the resting drift is more than half the stick's total range: no deadzone can hide that
// (the suggestion is capped at MaxPercent) and the stick or controller should be replaced.
inline bool DriftExceedsHalf(float drift_fraction) { return drift_fraction > 0.5f; }

inline int SuggestDeadzone(float drift_fraction, bool *clamped = nullptr) {
    const float pct = drift_fraction * 100.0f;
    int v;
    if (pct < 0.05f)        v = 0;
    else if (pct <= 2.0001f) v = static_cast<int>(CalMarginPercent);
    else                    v = static_cast<int>(std::lround(pct)) + static_cast<int>(CalMarginPercent);
    bool c = false;
    if (v > MaxPercent) { v = MaxPercent; c = true; }
    if (clamped) *clamped = c;
    return v;
}

// Saturation point (percent) so that the weakest direction (`reach_fraction`, fraction of full travel)
// still reads full deflection. It is measured the same way the filter applies it: in the travel left
// after the deadzone with "smooth edge" (rescale) on, in raw travel with it off. Rounds down, and
// returns 100 when the stick already reaches (nearly) everything. Returns false when the stick barely
// gets out of the deadzone, where no sensible value can be suggested.
inline bool SuggestSaturation(float reach_fraction, int deadzone_percent, bool rescale, int &out) {
    const float reach = reach_fraction > 1.0f ? 1.0f : reach_fraction;
    const float d = deadzone_percent / 100.0f;
    if (reach <= d + 0.05f) return false;
    const float frac = rescale ? (reach - d) / (1.0f - d) : reach;
    int v = static_cast<int>(std::floor(frac * 100.0f + 0.0001f));
    if (v >= 98) v = 100;
    out = ClampSaturation(v);
    return true;
}

}  // namespace dz
