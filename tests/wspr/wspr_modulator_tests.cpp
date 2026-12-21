#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

#include "hl2/wspr/wspr_modulator.hpp"

using namespace hl2::wspr;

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

TEST_CASE("GenerateWsprAudio produces exactly 162 symbol periods of audio", "[wspr]") {
    std::array<uint8_t, 162> symbols{};
    const auto audio = GenerateWsprAudio(symbols, 1500.0f, 12000.0f);
    CHECK(audio.size() == static_cast<size_t>(std::lround(162 * kWsprSymbolPeriodSeconds * 12000.0)));
}

TEST_CASE("GenerateWsprAudio stays within [-1, 1] with constant (unramped) amplitude", "[wspr]") {
    std::array<uint8_t, 162> symbols{};
    for (size_t i = 0; i < symbols.size(); ++i) symbols[i] = static_cast<uint8_t>(i % 4);
    const auto audio = GenerateWsprAudio(symbols, 1500.0f, 12000.0f);
    for (float s : audio) CHECK(std::abs(s) <= 1.0001f);
    // No ramp (see wspr_modulator.hpp's own remarks on why) - full
    // amplitude right from the first sample, unlike FT8/FT4.
    CHECK(std::abs(audio.front()) > 0.9f);
}

TEST_CASE("GenerateWsprAudio puts each constant-symbol tone at exactly base + symbol*1.4648 Hz", "[wspr]") {
    constexpr float kSampleRate = 12000.0f;
    constexpr float kBase = 1500.0f;
    for (uint8_t tone = 0; tone < 4; ++tone) {
        INFO("tone " << static_cast<int>(tone));
        std::array<uint8_t, 162> symbols{};
        symbols.fill(tone);
        const auto audio = GenerateWsprAudio(symbols, kBase, kSampleRate);
        const float expectedFreq = kBase + static_cast<float>(tone) * static_cast<float>(kWsprToneSpacingHz);
        const float correct = ToneCorrelation(audio, kSampleRate, 10.0f, 80.0f, expectedFreq);
        CHECK(correct > 0.9f);
        const float neighbor = ToneCorrelation(audio, kSampleRate, 10.0f, 80.0f,
                                                 expectedFreq + static_cast<float>(kWsprToneSpacingHz));
        CHECK(neighbor < 0.1f);
    }
}
