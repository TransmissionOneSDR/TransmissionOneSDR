#pragma once

// What the SWR chart's strip under the graph shows (2026-12-21, user: the band data, SSB, FT8 and so on, under the chart): the chosen region's
// band plan (CW, data, SSB, FM) over the swept range, and the usual calling frequencies of the digital modes. No painting here, so it can be tested.

#include "radio_constants.hpp"

#include <algorithm>
#include <vector>

namespace hl2::gui {

struct SwrStripSegment {
    double startMhz = 0.0;
    double stopMhz = 0.0;
    BandSegmentMode mode = BandSegmentMode::Phone;
};

struct SwrStripMark {
    double mhz = 0.0;        // the dial frequency
    double widthMhz = 0.0;   // how much of the band the signal takes
    const char* label = "";
};

/// The band plan segments of `region` that touch [startMhz, stopMhz], cut to it, in frequency order. Shortwave broadcast bars are left out.
[[nodiscard]] inline std::vector<SwrStripSegment> SwrStripSegments(BandPlanRegion region, double startMhz, double stopMhz) {
    std::vector<SwrStripSegment> out;
    for (const BandSegment& segment : BandPlanSegmentsForRegion(region)) {
        if (segment.Mode == BandSegmentMode::Broadcast) continue;
        const double low = segment.LowHz / 1e6, high = segment.HighHz / 1e6;
        if (high <= startMhz || low >= stopMhz) continue;
        out.push_back({std::max(low, startMhz), std::min(high, stopMhz), segment.Mode});
    }
    std::sort(out.begin(), out.end(), [](const SwrStripSegment& a, const SwrStripSegment& b) { return a.startMhz < b.startMhz; });
    return out;
}

/// The usual FT8, FT4 and WSPR dial frequencies (the same ones the Settings band lists use), in frequency order.
[[nodiscard]] inline const std::vector<SwrStripMark>& SwrStripAllMarks() {
    static const std::vector<SwrStripMark> marks = [] {
        std::vector<SwrStripMark> all;
        for (const double mhz : {1.840, 3.573, 5.357, 7.074, 10.136, 14.074, 18.100, 21.074, 24.915, 27.265, 28.074}) all.push_back({mhz, 0.003, "FT8"});
        for (const double mhz : {3.575, 7.0475, 10.140, 14.080, 18.104, 21.140, 24.919, 28.180}) all.push_back({mhz, 0.003, "FT4"});
        for (const double mhz : {1.8366, 3.5686, 7.0386, 10.1387, 14.0956, 18.1046, 21.0946, 24.9246, 28.1246}) all.push_back({mhz, 0.0002, "WSPR"});
        std::sort(all.begin(), all.end(), [](const SwrStripMark& a, const SwrStripMark& b) { return a.mhz < b.mhz; });
        return all;
    }();
    return marks;
}

/// The marks whose signal falls inside [startMhz, stopMhz].
[[nodiscard]] inline std::vector<SwrStripMark> SwrStripMarks(double startMhz, double stopMhz) {
    std::vector<SwrStripMark> out;
    for (const SwrStripMark& mark : SwrStripAllMarks()) {
        if (mark.mhz + mark.widthMhz >= startMhz && mark.mhz <= stopMhz) out.push_back(mark);
    }
    return out;
}

}  // namespace hl2::gui
