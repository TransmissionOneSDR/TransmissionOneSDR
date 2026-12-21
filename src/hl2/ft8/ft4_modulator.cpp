#include "hl2/ft8/ft4_modulator.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::ft8 {

namespace {
// Same closed-form Gaussian pulse as ft8_modulator.cpp's GaussianPulse
// (QEX paper Eq. 3), parameterized by BT so it can be shared in spirit
// between FT8 (BT=2) and FT4 (BT=1) even though each lives in its own
// translation unit (small enough, and different enough in its call sites'
// surrounding ramp logic, that a shared helper wasn't worth the coupling).
double GaussianPulse(double t, double symbolPeriod, double bt) {
    const double k = std::numbers::pi * std::sqrt(2.0 / std::log(2.0));
    const double b = bt / symbolPeriod;
    return (std::erf(k * b * (t + symbolPeriod / 2.0)) - std::erf(k * b * (t - symbolPeriod / 2.0))) /
           (2.0 * symbolPeriod);
}

// FT4's own ramp: a full raised-cosine half-cycle spans the ENTIRE first
// symbol (0 to T, going 0->1) and the entire last symbol (time-reversed,
// 1->0) - unlike FT8's partial-symbol (T/8) ramp.
double RampEnvelope(double tFromStart, double tFromEnd, double symbolPeriod) {
    auto raisedCosine = [&](double t) {
        if (t >= symbolPeriod) return 1.0;
        if (t <= 0.0) return 0.0;
        return 0.5 * (1.0 - std::cos(std::numbers::pi * t / symbolPeriod));
    };
    return std::min(raisedCosine(tFromStart), raisedCosine(tFromEnd));
}

} // namespace

std::vector<std::complex<float>> GenerateFt4Phasor(const std::array<uint8_t, 105>& symbols, float baseFrequencyHz,
                                     float sampleRateHz) {
    constexpr double kBt = 1.0;
    constexpr int kSymbolCount = 105;
    constexpr double kSymbolPeriod = kFt4SymbolPeriodSeconds;
    const double totalDuration = kSymbolCount * kSymbolPeriod;
    const auto sampleCount = static_cast<size_t>(std::lround(totalDuration * sampleRateHz));

    std::vector<std::complex<float>> samples(sampleCount);
    const double dt = 1.0 / static_cast<double>(sampleRateHz);
    const double baseFreq = static_cast<double>(baseFrequencyHz);
    // Double-precision phase accumulation throughout - see
    // ft8_modulator.cpp's own remarks on why float isn't enough here.
    double phase = 0.0;

    for (size_t n = 0; n < sampleCount; ++n) {
        const double t = static_cast<double>(n) * dt;

        const int centerSymbol = static_cast<int>(t / kSymbolPeriod);
        double freqDeviation = 0.0;
        for (int s = centerSymbol - 1; s <= centerSymbol + 1; ++s) {
            if (s < 0 || s >= kSymbolCount) continue;
            const double symbolCenterTime = (static_cast<double>(s) + 0.5) * kSymbolPeriod;
            const double pulse = GaussianPulse(t - symbolCenterTime, kSymbolPeriod, kBt);
            freqDeviation += static_cast<double>(symbols[static_cast<size_t>(s)]) * pulse;
        }

        phase += 2.0 * std::numbers::pi * freqDeviation * dt;
        const double envelope = RampEnvelope(t, totalDuration - t, kSymbolPeriod);
        const double angle = 2.0 * std::numbers::pi * baseFreq * t + phase;
        samples[n] = {static_cast<float>(envelope * std::cos(angle)), static_cast<float>(envelope * std::sin(angle))};
    }
    return samples;
}

std::vector<float> GenerateFt4Audio(const std::array<uint8_t, 105>& symbols, float baseFrequencyHz, float sampleRateHz) {
    const auto phasor = GenerateFt4Phasor(symbols, baseFrequencyHz, sampleRateHz);
    std::vector<float> samples(phasor.size());
    for (size_t n = 0; n < phasor.size(); ++n) samples[n] = phasor[n].real();
    return samples;
}

} // namespace hl2::ft8
