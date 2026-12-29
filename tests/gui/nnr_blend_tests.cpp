#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <vector>
#include "hl2/audio/rx_denoiser.hpp"
#include "nnr_blend.hpp"

TEST_CASE("The unfiltered sound is held back as long as RNNoise takes", "[nnrblend]") {
    hl2::audio::StreamDenoiser denoiser;
    denoiser.Use(hl2::audio::MakeRnNoiseDenoiser());
    // A voice-like buzz with a gliding pitch, in syllables: nothing in it repeats, so only the true delay lines it up.
    std::vector<float> in(48000 * 4), out;
    double phase = 0.0;
    for (std::size_t n = 0; n < in.size(); ++n) {
        const double t = static_cast<double>(n) / 48000.0;
        phase += 2.0 * 3.14159265358979 * (110.0 + 25.0 * t + 8.0 * std::sin(9.0 * t)) / 48000.0;
        double v = 0.0;
        for (int k = 1; k <= 20; ++k) v += std::sin(k * phase) / k;
        in[n] = static_cast<float>(0.15 * v * std::max(0.0, std::sin(3.14159265358979 * 3.0 * t)));
    }
    for (std::size_t at = 0; at + 512 <= in.size(); at += 512) {
        std::vector<float> block(in.begin() + at, in.begin() + at + 512);
        denoiser.Process(block, true);
        out.insert(out.end(), block.begin(), block.end());
    }
    std::size_t best = 0;
    double most = -1e30;
    for (std::size_t lag = 0; lag <= 3000; ++lag) {
        double sum = 0.0;
        for (std::size_t n = 48000; n < out.size() - 3000; ++n) sum += static_cast<double>(out[n + lag]) * in[n];
        if (sum > most) { most = sum; best = lag; }
    }
    std::printf("measured delay %zu\n", best);
    CHECK(std::abs(static_cast<int>(best) - static_cast<int>(hl2::gui::NnrBlend::kDelay)) <= 8);
}

TEST_CASE("NnrBlend mixes by share", "[nnrblend]") {
    hl2::gui::NnrBlend blend;
    const std::vector<float> dry(hl2::gui::NnrBlend::kDelay * 2, 1.0f);
    std::vector<float> wet(dry.size(), 0.0f);
    blend.Apply(dry, wet, 0.75f);
    CHECK(wet.front() == 0.0f);
    CHECK(wet.back() == 0.25f);
}
