#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

#include "hl2/ft8/ft8_modulator.hpp"

using namespace hl2::ft8;

namespace {
// A simple coherent matched-filter magnitude: how strongly `samples` (over
// [startSec, startSec+durationSec)) correlates with a pure tone at
// `freqHz`. 1.0 for a perfect, fully-correlated match at unit amplitude;
// much smaller for the wrong frequency or for noise.
float ToneCorrelation(const std::vector<float>& samples, float sampleRateHz, float startSec, float durationSec,
                       float freqHz) {
    const auto start = static_cast<size_t>(startSec * sampleRateHz);
    const auto count = static_cast<size_t>(durationSec * sampleRateHz);
    double i = 0.0, q = 0.0;
    for (size_t n = 0; n < count; ++n) {
        const float t = static_cast<float>(start + n) / sampleRateHz;
        const double angle = 2.0 * std::numbers::pi * freqHz * t;
        i += samples[start + n] * std::cos(angle);
        q += samples[start + n] * std::sin(angle);
    }
    i *= 2.0 / static_cast<double>(count);
    q *= 2.0 / static_cast<double>(count);
    return static_cast<float>(std::sqrt(i * i + q * q));
}
} // namespace

TEST_CASE("GenerateFt8Audio produces exactly 79 symbol periods of audio", "[ft8]") {
    std::array<uint8_t, 79> symbols{};
    const auto audio = GenerateFt8Audio(symbols, 1000.0f, 12000.0f);
    CHECK(audio.size() == static_cast<size_t>(std::lround(79 * kFt8SymbolPeriodSeconds * 12000.0f)));
}

TEST_CASE("GenerateFt8Audio stays within [-1, 1] and ramps up/down at the start/end", "[ft8]") {
    std::array<uint8_t, 79> symbols{};
    for (size_t i = 0; i < symbols.size(); ++i) symbols[i] = static_cast<uint8_t>(i % 8);
    const auto audio = GenerateFt8Audio(symbols, 1500.0f, 12000.0f);
    for (float s : audio) CHECK(std::abs(s) <= 1.0001f);
    // Right at the very start/end the envelope must be near zero; well
    // inside the first/last symbol the ramp (20 ms, 240 samples at 12kHz)
    // should already be essentially fully open.
    CHECK(std::abs(audio.front()) < 0.05f);
    CHECK(std::abs(audio.back()) < 0.05f);
}

TEST_CASE("GenerateFt8Audio puts each constant-symbol tone at exactly base + symbol*6.25 Hz", "[ft8]") {
    constexpr float kSampleRate = 12000.0f;
    constexpr float kBase = 1000.0f;
    for (uint8_t tone = 0; tone < 8; ++tone) {
        INFO("tone " << static_cast<int>(tone));
        std::array<uint8_t, 79> symbols{};
        symbols.fill(tone);
        const auto audio = GenerateFt8Audio(symbols, kBase, kSampleRate);
        const float expectedFreq = kBase + static_cast<float>(tone) * kFt8ToneSpacingHz;
        // Measure well inside the transmission, away from the start/end
        // ramps, over several symbol periods.
        const float correctCorrelation = ToneCorrelation(audio, kSampleRate, 2.0f, 8.0f, expectedFreq);
        CHECK(correctCorrelation > 0.9f);
        // An adjacent tone (one FT8 bin away) must correlate much less -
        // confirms the synthesized frequency isn't off by some scale
        // error that happens to still "look like a tone."
        const float neighborCorrelation = ToneCorrelation(audio, kSampleRate, 2.0f, 8.0f, expectedFreq + kFt8ToneSpacingHz);
        CHECK(neighborCorrelation < 0.1f);
    }
}
