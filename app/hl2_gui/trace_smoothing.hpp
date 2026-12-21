#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace hl2::gui {

/// How much the TX spectrum trace is smoothed (Settings, beside the other TX spectrum options).
struct TraceSmoothing {
    double averageSeconds;   // averaging from frame to frame; 0 = none
    int acrossDivisor;       // the trace is also averaged across 1/this of its points; 0 = not at all
};

/// Level 0 Off, 1 Light, 2 Medium, 3 Strong; anything else is taken as the nearest of those.
inline TraceSmoothing TraceSmoothingFor(int level) {
    static constexpr TraceSmoothing levels[] = {{0.0, 0}, {0.08, 800}, {0.15, 400}, {0.30, 200}};
    return levels[std::clamp(level, 0, 3)];
}

/// Two passes of a moving average: rounds off the jagged edges and leaves a flat line where it is.
inline void SmoothTraceAcross(std::vector<float>& values, int divisor) {
    if (divisor <= 0 || values.size() < 3) return;
    const std::ptrdiff_t size = static_cast<std::ptrdiff_t>(values.size());
    const std::ptrdiff_t reach = std::max<std::ptrdiff_t>(1, size / divisor);
    std::vector<double> sum(values.size() + 1, 0.0);
    for (int pass = 0; pass < 2; ++pass) {
        for (std::size_t i = 0; i < values.size(); ++i) sum[i + 1] = sum[i] + values[i];
        for (std::ptrdiff_t i = 0; i < size; ++i) {
            const std::ptrdiff_t from = std::max<std::ptrdiff_t>(0, i - reach), to = std::min(size, i + reach + 1);
            values[static_cast<std::size_t>(i)] = static_cast<float>((sum[static_cast<std::size_t>(to)] - sum[static_cast<std::size_t>(from)]) / (to - from));
        }
    }
}

} // namespace hl2::gui
