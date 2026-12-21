#include "hl2/jtty/jtty_modulator.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::jtty {

namespace {

// Gaussian-smoothed frequency pulse, unit area, spanning about three symbols; t is in symbols. bt is the bandwidth-time product.
double GfskPulse(double bt, double t) {
    const double c = std::numbers::pi * std::sqrt(2.0 / std::log(2.0));
    return 0.5 * (std::erf(c * bt * (t + 0.5)) - std::erf(c * bt * (t - 0.5)));
}

} // namespace

std::vector<uint8_t> MessageTones(const std::vector<Payload>& payloads) {
    std::vector<uint8_t> tones;
    tones.reserve(payloads.size() * kFrameSymbols);
    for (const auto& payload : payloads) {
        const auto frame = EncodeFrame(payload);
        tones.insert(tones.end(), frame.begin(), frame.end());
    }
    return tones;
}

std::vector<float> GenerateJttyAudio(const std::vector<uint8_t>& tones, double baseFrequencyHz, double sampleRateHz) {
    const int nsym = static_cast<int>(tones.size());
    const int nsps = static_cast<int>(std::lround(kSymbolSeconds * sampleRateHz));
    if (nsym <= 0 || nsps <= 0) return {};
    constexpr double kBt = 2.0;
    const double twoPi = 2.0 * std::numbers::pi;

    std::vector<double> pulse(static_cast<size_t>(3 * nsps));
    for (int i = 0; i < 3 * nsps; ++i) pulse[static_cast<size_t>(i)] = GfskPulse(kBt, (i + 1 - 1.5 * nsps) / nsps);

    // Frequency deviation: every symbol contributes its tone number times the smoothed pulse, three symbols wide. The first and
    // last symbols are extended by dummy symbols equal to themselves so the ends are not pulled towards zero.
    std::vector<double> dphi(static_cast<size_t>(nsym + 2) * static_cast<size_t>(nsps), 0.0);
    const double peak = twoPi / nsps; // modulation index 1: one tone step = one baud
    for (int j = 0; j < nsym; ++j) {
        const size_t begin = static_cast<size_t>(j) * static_cast<size_t>(nsps);
        for (int i = 0; i < 3 * nsps; ++i) dphi[begin + static_cast<size_t>(i)] += peak * pulse[static_cast<size_t>(i)] * tones[static_cast<size_t>(j)];
    }
    for (int i = 0; i < 2 * nsps; ++i) {
        dphi[static_cast<size_t>(i)] += peak * tones.front() * pulse[static_cast<size_t>(nsps + i)];
        dphi[static_cast<size_t>(nsym) * static_cast<size_t>(nsps) + static_cast<size_t>(i)] += peak * tones.back() * pulse[static_cast<size_t>(i)];
    }

    const double carrier = twoPi * baseFrequencyHz / sampleRateHz;
    const size_t total = static_cast<size_t>(nsym) * static_cast<size_t>(nsps);
    std::vector<float> wave(total);
    double phase = 0.0;
    for (size_t k = 0; k < total; ++k) {
        wave[k] = static_cast<float>(std::sin(phase));
        phase = std::fmod(phase + dphi[static_cast<size_t>(nsps) + k] + carrier, twoPi);
        if (phase < 0.0) phase += twoPi;
    }

    // Raised-cosine amplitude ramps over the first and last eighth of a symbol.
    const int ramp = static_cast<int>(std::lround(nsps / 8.0));
    for (int i = 0; i < ramp; ++i) {
        const double up = (1.0 - std::cos(twoPi * i / (2.0 * ramp))) / 2.0;
        const double down = (1.0 + std::cos(twoPi * i / (2.0 * ramp))) / 2.0;
        wave[static_cast<size_t>(i)] = static_cast<float>(wave[static_cast<size_t>(i)] * up);
        const size_t tail = total - static_cast<size_t>(ramp) + static_cast<size_t>(i);
        wave[tail] = static_cast<float>(wave[tail] * down);
    }
    return wave;
}

} // namespace hl2::jtty
