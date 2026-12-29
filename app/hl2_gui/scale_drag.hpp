#pragma once

// Dragging the spectrum or the waterfall up or down slides its level (dB) range, as in Transmission Two (2026-11-26).

#include <algorithm>
#include <cmath>
#include <utility>

namespace hl2::gui {

/// A press has to move this far up or down, and further than sideways, to be a drag of the scale rather than a click.
inline constexpr int kScaleDragStartPixels = 5;

[[nodiscard]] inline bool StartsScaleDrag(int dxPixels, int dyPixels) {
    return std::abs(dyPixels) >= kScaleDragStartPixels && std::abs(dyPixels) > std::abs(dxPixels);
}

/// The range after a drag of `dyPixels` (down is positive) on a display `heightPixels` tall. The range keeps its size and only moves:
/// down raises the numbers, so the picture follows the mouse down. It stops at -200 and +40 dB.
[[nodiscard]] inline std::pair<float, float> SlideDbRange(float lowDb, float highDb, int dyPixels, int heightPixels) {
    constexpr float kFloorDb = -200.0f;
    constexpr float kCeilingDb = 40.0f;
    float delta = static_cast<float>(dyPixels) * (highDb - lowDb) / static_cast<float>(std::max(80, heightPixels));
    delta = std::clamp(delta, std::min(0.0f, kFloorDb - lowDb), std::max(0.0f, kCeilingDb - highDb));
    delta = std::round(delta);
    return {lowDb + delta, highDb + delta};
}

} // namespace hl2::gui
