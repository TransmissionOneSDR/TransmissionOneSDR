#include "hl2/ft8/ft8_modulator.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::ft8 {

namespace {
// QEX paper Eq. 3: the Gaussian-smoothed frequency-deviation pulse,
// normalized to unit area, with -3dB bandwidth B = BT/T. k is the
// constant that makes the normalization exact; solving the paper's stated
// numeric value (k = 5.336...) against the closed form gives
// k = pi*sqrt(2/ln(2)).
double GaussianPulse(double t, double symbolPeriod, double bt) {
    const double k = std::numbers::pi * std::sqrt(2.0 / std::log(2.0));
    const double b = bt / symbolPeriod;
    return (std::erf(k * b * (t + symbolPeriod / 2.0)) - std::erf(k * b * (t - symbolPeriod / 2.0))) /
           (2.0 * symbolPeriod);
}

// QEX paper, Fig. 4: a raised-cosine amplitude ramp over the first (and,
// time-reversed, last) T/8 = 20 ms of the transmission.
double RampEnvelope(double tFromStart, double tFromEnd, double symbolPeriod) {
    const double rampDuration = symbolPeriod / 8.0;
    auto raisedCosine = [&](double t) {
        if (t >= rampDuration) return 1.0;
        if (t <= 0.0) return 0.0;
        return 0.5 * (1.0 - std::cos(std::numbers::pi * t / rampDuration));
    };
    return std::min(raisedCosine(tFromStart), raisedCosine(tFromEnd));
}

} // namespace

std::vector<std::complex<float>> GenerateFt8Phasor(const std::array<uint8_t, 79>& symbols, float baseFrequencyHz,
                                     float sampleRateHz) {
    constexpr double kBt = 2.0;
    constexpr int kSymbolCount = 79;
    constexpr double kSymbolPeriod = kFt8SymbolPeriodSeconds;
    const double totalDuration = kSymbolCount * kSymbolPeriod;
    const auto sampleCount = static_cast<size_t>(std::lround(totalDuration * sampleRateHz));

    std::vector<std::complex<float>> samples(sampleCount);
    const double dt = 1.0 / static_cast<double>(sampleRateHz);
    const double baseFreq = static_cast<double>(baseFrequencyHz);
    // Phase and time are accumulated in double throughout: a ~13-second
    // tone at ~1kHz accumulates on the order of 10^5 radians of phase, at
    // which point float (≈7 significant decimal digits) resolves phase to
    // only ≈0.01 rad per representable step - enough rounding to
    // measurably shift the demodulated tone frequency (caught by this
    // module's own matched-filter test). Only the final sample is
    // narrowed to float.
    double phase = 0.0;

    for (size_t n = 0; n < sampleCount; ++n) {
        const double t = static_cast<double>(n) * dt;

        // Eq. 1: frequency deviation is the sum of each symbol's own
        // Gaussian pulse, contributed only by the current symbol and its
        // immediate neighbors (GFSK with BT=2 has negligible energy
        // beyond one adjacent symbol either side, per the paper's own
        // "significant ISI is present only between immediately adjacent
        // pulses" remark).
        const int centerSymbol = static_cast<int>(t / kSymbolPeriod);
        double freqDeviation = 0.0;
        for (int s = centerSymbol - 1; s <= centerSymbol + 1; ++s) {
            if (s < 0 || s >= kSymbolCount) continue;
            const double symbolCenterTime = (static_cast<double>(s) + 0.5) * kSymbolPeriod;
            const double pulse = GaussianPulse(t - symbolCenterTime, kSymbolPeriod, kBt);
            // p(t) is itself normalized to unit area (Eq. 2), so at a
            // rectangular-pulse-equivalent height of ~1/T it already
            // contributes exactly bn/T = bn * kFt8ToneSpacingHz at its own
            // center - no separate tone-spacing factor belongs here (h=1).
            freqDeviation += static_cast<double>(symbols[static_cast<size_t>(s)]) * pulse;
        }

        phase += 2.0 * std::numbers::pi * freqDeviation * dt;
        const double envelope = RampEnvelope(t, totalDuration - t, kSymbolPeriod);
        const double angle = 2.0 * std::numbers::pi * baseFreq * t + phase;
        samples[n] = {static_cast<float>(envelope * std::cos(angle)), static_cast<float>(envelope * std::sin(angle))};
    }
    return samples;
}

std::vector<float> GenerateFt8Audio(const std::array<uint8_t, 79>& symbols, float baseFrequencyHz, float sampleRateHz) {
    const auto phasor = GenerateFt8Phasor(symbols, baseFrequencyHz, sampleRateHz);
    std::vector<float> samples(phasor.size());
    for (size_t n = 0; n < phasor.size(); ++n) samples[n] = phasor[n].real();
    return samples;
}

} // namespace hl2::ft8
