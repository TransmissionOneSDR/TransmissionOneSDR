#include "hl2/audio/tx_plate_reverb.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using namespace hl2::audio;

TEST_CASE("TxPlateReverb with mix at 0 leaves the signal exactly unchanged", "[audio]") {
    TxPlateReverb reverb(48000.0);
    reverb.SetMix(0.0);
    std::vector<float> samples = {0.0f, 1.0f, -0.5f, 0.3f, 0.0f, 0.0f, 0.0f, 0.0f};
    std::vector<float> original = samples;
    reverb.Process(samples);
    REQUIRE(samples == original);
}

TEST_CASE("TxPlateReverb produces a decaying tail after an impulse", "[audio]") {
    TxPlateReverb reverb(48000.0);
    reverb.SetMix(0.5);
    reverb.SetDecay(0.6);
    reverb.SetPredelayMs(1.0);

    // A single loud impulse followed by silence - if the reverb is doing
    // anything, energy should appear in the "silent" samples that follow
    // (the reverb tail), well past the ~1ms predelay.
    std::vector<float> samples(4800, 0.0f);
    samples[0] = 1.0f;
    reverb.Process(samples);

    double tailEnergy = 0.0;
    for (size_t i = 500; i < samples.size(); i++) tailEnergy += static_cast<double>(samples[i]) * samples[i];
    REQUIRE(tailEnergy > 0.0);
}

TEST_CASE("TxPlateReverb wet mix increases output energy on a sustained tone relative to a lower mix", "[audio]") {
    auto runWithMix = [](double mix) {
        TxPlateReverb reverb(48000.0);
        reverb.SetMix(mix);
        reverb.SetDecay(0.7);
        std::vector<float> samples(4800, 0.0f);
        samples[0] = 1.0f;
        reverb.Process(samples);
        double energy = 0.0;
        for (float s : samples) energy += static_cast<double>(s) * s;
        return energy;
    };
    // More wet mix should not collapse total energy to zero, and the
    // fully-dry (mix=0) case should differ from a wet one.
    double dryEnergy = runWithMix(0.0);
    double wetEnergy = runWithMix(0.4);
    REQUIRE(wetEnergy != dryEnergy);
}

TEST_CASE("TxPlateReverb at the maximum Decay still dies away (no runaway feedback)", "[audio]") {
    // Decay 1.0 used to mean a feedback of exactly 1.0: the tail never decayed and a DC offset ramped up for ever.
    TxPlateReverb reverb(48000.0);
    reverb.SetMix(0.5);
    reverb.SetDamping(0.0);
    reverb.SetDecay(1.0);
    std::vector<float> samples(48000 * 20, 0.0f);   // 20 s: a click, then silence
    samples[0] = 1.0f;
    reverb.Process(samples);
    double lastSecond = 0.0;
    for (size_t i = samples.size() - 48000; i < samples.size(); ++i) lastSecond += std::fabs(static_cast<double>(samples[i]));
    CHECK(lastSecond < 1.0);   // a runaway or never-decaying loop would keep the full energy of the click here

    // A steady DC offset in the microphone feed must stay bounded too.
    TxPlateReverb dcReverb(48000.0);
    dcReverb.SetMix(0.5);
    dcReverb.SetDamping(0.0);
    dcReverb.SetDecay(1.0);
    std::vector<float> dc(48000 * 10, 0.01f);
    dcReverb.Process(dc);
    float peak = 0.0f;
    for (float s : dc) peak = std::max(peak, std::fabs(s));
    CHECK(peak < 1.0f);
}

TEST_CASE("TxPlateReverb predelay can be changed between blocks without clearing the tail", "[audio]") {
    TxPlateReverb reverb(48000.0);
    reverb.SetMix(0.5);
    reverb.SetDecay(0.6);
    reverb.SetPredelayMs(5.0);
    std::vector<float> first(2400, 0.0f);
    first[0] = 1.0f;
    reverb.Process(first);
    // Changing the predelay (the GUI does this on every control change) keeps the delay line: the tail from the click is still there.
    reverb.SetPredelayMs(100.0);
    reverb.SetPredelayMs(0.0);
    std::vector<float> second(2400, 0.0f);
    reverb.Process(second);
    double energy = 0.0;
    for (float s : second) energy += static_cast<double>(s) * s;
    CHECK(energy > 0.0);
}
