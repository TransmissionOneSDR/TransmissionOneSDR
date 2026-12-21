#include "hl2/hardware/antenna_band_mapper.hpp"

#include <array>

namespace hl2::hardware {

namespace {
struct BandRange {
    uint32_t LowHz;
    uint32_t HighHz;
    int Number;
};

// Same real band edges as app/hl2_gui/main_window.cpp's own kBands -
// standard amateur allocations, 11m widened
// to the user's own real CB/freeband operating range per an earlier
// explicit request. Band numbers match the antenna switch/amplifier
// protocol's own 1-10 scheme, NOT array index.
constexpr std::array<BandRange, 10> kBandRanges = {{
    {1'800'000, 2'000'000, 1},    // 160m
    {3'500'000, 4'000'000, 2},    // 80m
    {7'000'000, 7'300'000, 3},    // 40m
    {10'100'000, 10'150'000, 4},  // 30m
    {14'000'000, 14'350'000, 5},  // 20m
    {18'068'000, 18'168'000, 6},  // 17m
    {21'000'000, 21'450'000, 7},  // 15m
    {24'890'000, 24'990'000, 8},  // 12m
    {28'000'000, 29'700'000, 9},  // 10m
    {25'615'000, 27'999'000, 10}, // 11m / CB, freeband-widened
}};
} // namespace

int FreqHzToBand(uint32_t freqHz) {
    for (const auto& range : kBandRanges) {
        if (freqHz >= range.LowHz && freqHz <= range.HighHz) return range.Number;
    }
    return 0;
}

} // namespace hl2::hardware
