#pragma once

// SDRplay: widening the main spectrum past the usual 192 kHz, using the 5 MHz overview from the SDRplay helper.
// Positions run from 0 (the usual view) down to kSliderMin (everything); the Wide slider passes its value negated.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace hl2::gui::widezoom {

constexpr int kSliderMin = -100;   // the whole overview
constexpr double kNarrowSpanHz = 192000.0;

/// How much spectrum is on screen at a position below 0: an even zoom from 192 kHz out to all of the overview.
[[nodiscard]] inline double ShownSpanHz(int slider, double wideSpanHz) {
    const double out = std::clamp(static_cast<double>(slider) / kSliderMin, 0.0, 1.0);
    return kNarrowSpanHz * std::pow(std::max(1.0, wideSpanHz / kNarrowSpanHz), out);
}

struct Window {
    double loHz = 0.0, hiHz = 0.0;
};

/// The part of the overview to show: centred on the tuned frequency, moved by the pan slider (0..1, 0.5 centred), and kept
/// inside what the overview covers.
[[nodiscard]] inline Window ShownWindow(double tunedHz, double pan, double shownHz, double centreHz, double wideSpanHz) {
    const double shown = std::min(shownHz, wideSpanHz);
    const double lowest = centreHz - wideSpanHz / 2.0;
    const double lo = std::clamp(tunedHz + (pan - 0.5) * wideSpanHz - shown / 2.0, lowest, lowest + wideSpanHz - shown);
    return {lo, lo + shown};
}

/// `columns` levels across the window: the strongest point under each column, so that narrow signals are not lost. Where a
/// column is narrower than a point, it is drawn on the line between the two points, so that there are no steps.
[[nodiscard]] inline std::vector<float> Columns(const std::vector<float>& db, double centreHz, double wideSpanHz, Window window, std::size_t columns) {
    std::vector<float> out(columns, 0.0f);
    if (db.size() < 2 || wideSpanHz <= 0.0 || columns == 0) return out;
    const double lowest = centreHz - wideSpanHz / 2.0, perPoint = wideSpanHz / static_cast<double>(db.size() - 1);
    const double each = (window.hiHz - window.loHz) / static_cast<double>(columns);
    const int last = static_cast<int>(db.size()) - 1;
    for (std::size_t x = 0; x < columns; ++x) {
        const double first = (window.loHz + each * static_cast<double>(x) - lowest) / perPoint;
        if (each < perPoint) {
            const double at = std::clamp(first + each / perPoint / 2.0, 0.0, static_cast<double>(last));
            const int left = std::min(static_cast<int>(at), last - 1);
            const float part = static_cast<float>(at - left);
            out[x] = db[static_cast<std::size_t>(left)] * (1.0f - part) + db[static_cast<std::size_t>(left) + 1] * part;
            continue;
        }
        const int a = std::clamp(static_cast<int>(first), 0, last);
        const int b = std::clamp(static_cast<int>(first + each / perPoint), a, last);
        out[x] = *std::max_element(db.begin() + a, db.begin() + b + 1);
    }
    return out;
}

/// Moves `shown` towards the latest frame, so that the picture flows between frames instead of jumping: `elapsedMs` since the
/// last move. A frame of another size is taken as it is.
inline void Ease(std::vector<float>& shown, const std::vector<float>& latest, double elapsedMs) {
    constexpr double kTimeMs = 70.0;
    if (shown.size() != latest.size()) {
        shown = latest;
        return;
    }
    const float part = static_cast<float>(1.0 - std::exp(-std::max(0.0, elapsedMs) / kTimeMs));
    for (std::size_t i = 0; i < shown.size(); ++i) shown[i] += part * (latest[i] - shown[i]);
}

/// The noise floor: the level a fifth of the points lie under.
[[nodiscard]] inline float Floor(std::vector<float> levels) {
    if (levels.empty()) return 0.0f;
    const auto nth = levels.begin() + static_cast<std::ptrdiff_t>(levels.size() / 5);
    std::nth_element(levels.begin(), nth, levels.end());
    return *nth;
}

}  // namespace hl2::gui::widezoom
