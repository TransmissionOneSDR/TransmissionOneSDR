#include "hl2/audio/tx_finishing_chain.hpp"

#include <cmath>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using namespace hl2::audio;

// The voice-finishing chain (2026-10-09): a de-esser and a plate reverb, each with its own switch; a limiter guards the reverb.

TEST_CASE("TxFinishingChain is a complete no-op while both stages are off (the default)", "[audio]") {
    TxFinishingChain chain(48000.0);
    REQUIRE_FALSE(chain.IsDeEsserEnabled());
    REQUIRE_FALSE(chain.IsReverbEnabled());
    std::vector<float> samples(64, 0.5f);
    std::vector<float> original = samples;
    chain.Process(samples);
    REQUIRE(samples == original);
}

TEST_CASE("TxFinishingChain's reverb changes the audio once switched on", "[audio]") {
    TxFinishingChain chain(48000.0);
    chain.Reverb().SetMix(0.5);
    chain.SetReverbEnabled(true);
    // A short burst then silence: with reverb there is still sound in the "silence" afterwards.
    std::vector<float> samples(9600, 0.0f);
    for (size_t i = 0; i < 480; ++i) samples[i] = 0.4f * static_cast<float>(std::sin(2.0 * 3.14159265 * 1000.0 * static_cast<double>(i) / 48000.0));
    chain.Process(samples);
    double tail = 0.0;
    for (size_t i = 4800; i < 9600; ++i) tail += std::abs(samples[i]);
    REQUIRE(tail > 0.01);
}

TEST_CASE("TxFinishingChain's de-esser turns down a loud high-frequency tone", "[audio]") {
    TxFinishingChain chain(48000.0);
    chain.DeEsser().SetCenterFreqHz(6500.0);
    chain.DeEsser().SetThresholdDb(-30.0);
    chain.DeEsser().SetRatio(10.0);
    chain.SetDeEsserEnabled(true);
    std::vector<float> samples(48000);
    for (size_t i = 0; i < samples.size(); ++i) samples[i] = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265 * 6500.0 * static_cast<double>(i) / 48000.0));
    chain.Process(samples);
    float peak = 0.0f;
    for (size_t i = 24000; i < samples.size(); ++i) peak = std::max(peak, std::abs(samples[i]));
    REQUIRE(peak < 0.4f);   // clearly below the 0.5 it started at
}

TEST_CASE("TxFinishingChain keeps the reverb's output inside full scale", "[audio]") {
    TxFinishingChain chain(48000.0);
    chain.Reverb().SetMix(1.0);
    chain.SetReverbEnabled(true);
    std::vector<float> samples(9600, 1.35f);   // far over-scale input
    chain.Process(samples);
    for (float s : samples) REQUIRE(std::abs(s) <= 1.0f);
}
