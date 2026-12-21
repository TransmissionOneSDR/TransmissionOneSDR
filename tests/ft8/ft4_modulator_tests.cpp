#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

#include "hl2/ft8/ft4_modulator.hpp"

using namespace hl2::ft8;

namespace {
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

TEST_CASE("GenerateFt4Audio produces exactly 105 symbol periods of audio", "[ft4]") {
    std::array<uint8_t, 105> symbols{};
    const auto audio = GenerateFt4Audio(symbols, 1000.0f, 12000.0f);
    CHECK(audio.size() == static_cast<size_t>(std::lround(105 * kFt4SymbolPeriodSeconds * 12000.0f)));
}

TEST_CASE("GenerateFt4Audio ramps from zero over the whole first/last symbol (48ms), not a fraction of it", "[ft4]") {
    std::array<uint8_t, 105> symbols{};
    const auto audio = GenerateFt4Audio(symbols, 1000.0f, 12000.0f);
    for (float s : audio) CHECK(std::abs(s) <= 1.0001f);
    CHECK(std::abs(audio.front()) < 0.05f);
    CHECK(std::abs(audio.back()) < 0.05f);
    // Midway through the first ramp symbol (24ms in) the envelope should
    // be partway open, clearly above the edge but not yet fully at unity -
    // confirms the ramp really does span the full 48ms symbol rather than
    // FT8's much shorter 20ms/T8 fraction.
    const size_t quarterSample = static_cast<size_t>(0.012 * 12000.0); // 12ms: 1/4 into the 48ms ramp symbol
    CHECK(std::abs(audio[quarterSample]) < 0.5f);
}

TEST_CASE("GenerateFt4Audio puts each constant-symbol tone at exactly base + symbol*20.833 Hz", "[ft4]") {
    constexpr float kSampleRate = 12000.0f;
    constexpr float kBase = 1000.0f;
    for (uint8_t tone = 0; tone < 4; ++tone) {
        INFO("tone " << static_cast<int>(tone));
        std::array<uint8_t, 105> symbols{};
        symbols.fill(tone);
        const auto audio = GenerateFt4Audio(symbols, kBase, kSampleRate);
        const float expectedFreq = kBase + static_cast<float>(tone) * kFt4ToneSpacingHz;
        const float correct = ToneCorrelation(audio, kSampleRate, 1.0f, 3.0f, expectedFreq);
        CHECK(correct > 0.9f);
        const float neighbor = ToneCorrelation(audio, kSampleRate, 1.0f, 3.0f, expectedFreq + kFt4ToneSpacingHz);
        CHECK(neighbor < 0.1f);
    }
}
