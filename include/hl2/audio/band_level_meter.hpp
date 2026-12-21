#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <span>
#include <vector>

#include "hl2/audio/biquad.hpp"

namespace hl2::audio {

/// Band level meter (2026-10-09, for the animated receiver Graphic EQ): how loud the audio is in each equaliser band, measured with one
/// band-pass filter per band. Process() runs on the audio thread; LevelsDb() can be read from any thread (the GUI timer). A level rises
/// at once and falls away over about a quarter of a second, and keeps falling by itself if no audio arrives (muted, transmitting).
class BandLevelMeter {
public:
    static constexpr size_t kMaxBands = 16;

    BandLevelMeter(double sampleRate, const std::vector<double>& bandFreqsHz, double q = 2.0);

    void Process(std::span<const float> mono);

    /// One value per band, in dBFS-like units (about -100 for silence). Relative levels between bands are what matters.
    [[nodiscard]] std::vector<double> LevelsDb() const;

    [[nodiscard]] size_t BandCount() const { return _count; }

private:
    double _sampleRate;
    double _q;
    size_t _count = 0;
    std::array<Biquad, kMaxBands> _filters;
    std::array<std::atomic<float>, kMaxBands> _level;   // linear, peak-hold with decay
    std::atomic<int64_t> _lastUpdateNs{0};
};

} // namespace hl2::audio
