#include "hl2/wspr/wspr_modulator.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::wspr {

std::vector<float> GenerateWsprAudio(const std::array<uint8_t, 162>& symbols, float baseFrequencyHz,
                                      float sampleRateHz, int slowdown) {
    constexpr int kSymbolCount = 162;
    const double symbolPeriod = kWsprSymbolPeriodSeconds * slowdown;
    const double toneSpacing = kWsprToneSpacingHz / slowdown;
    const double totalDuration = kSymbolCount * symbolPeriod;
    const auto sampleCount = static_cast<size_t>(std::lround(totalDuration * sampleRateHz));

    std::vector<float> samples(sampleCount);
    const double dt = 1.0 / static_cast<double>(sampleRateHz);
    const double baseFreq = static_cast<double>(baseFrequencyHz);
    // Double-precision phase accumulation throughout - see
    // ft8_modulator.cpp's own remarks on why float isn't enough (WSPR's
    // ~110s transmission is even longer than FT8's 12.64s, so the same
    // precision concern applies more, not less).
    double phase = 0.0;

    for (size_t n = 0; n < sampleCount; ++n) {
        const double t = static_cast<double>(n) * dt;
        // Rectangular-pulse CPFSK: the instantaneous frequency deviation
        // is simply the current symbol's own tone value, held constant
        // for the whole symbol period, with phase integrated continuously
        // across the (sharp) symbol boundary - no Gaussian blending with
        // neighboring symbols (see this header's own remarks on why).
        const int symbolIndex = std::min(kSymbolCount - 1, static_cast<int>(t / symbolPeriod));
        const double freqDeviation = static_cast<double>(symbols[static_cast<size_t>(symbolIndex)]) * toneSpacing;

        phase += 2.0 * std::numbers::pi * freqDeviation * dt;
        samples[n] = static_cast<float>(std::cos(2.0 * std::numbers::pi * baseFreq * t + phase));
    }
    return samples;
}

} // namespace hl2::wspr
