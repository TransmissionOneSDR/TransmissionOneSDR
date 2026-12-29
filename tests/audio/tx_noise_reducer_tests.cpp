#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>
#include <random>

#include "hl2/audio/tx_noise_reducer.hpp"

using namespace hl2::audio;

namespace {

std::vector<float> Noise(size_t count, float sigma, unsigned seed) {
    std::mt19937 rng(seed);
    std::normal_distribution<float> dist(0.0f, sigma);
    std::vector<float> out(count);
    for (auto& v : out) v = dist(rng);
    return out;
}

double RmsDb(const float* data, size_t count) {
    double sum = 0.0;
    for (size_t i = 0; i < count; ++i) sum += static_cast<double>(data[i]) * data[i];
    return 10.0 * std::log10(sum / static_cast<double>(count) + 1e-20);
}

} // namespace

TEST_CASE("Noise profile needs a long enough, real recording", "[audio][nr]") {
    CHECK_FALSE(LearnNoiseProfile(Noise(2000, 0.01f, 1)).Valid());
    CHECK_FALSE(LearnNoiseProfile({}).Valid());
    CHECK(LearnNoiseProfile(Noise(48000, 0.01f, 1)).Valid());
}

TEST_CASE("Noise reduction turns room noise down but leaves a speech-like tone alone", "[audio][nr]") {
    const auto profile = LearnNoiseProfile(Noise(48000 * 2, 0.02f, 1));
    REQUIRE(profile.Valid());

    // One second of noise alone, then one second of a 1 kHz tone in the same kind of noise.
    auto noiseOnly = Noise(48000, 0.02f, 2);
    auto withTone = Noise(48000, 0.02f, 3);
    for (size_t i = 0; i < withTone.size(); ++i) withTone[i] += 0.3f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 1000.0 * static_cast<double>(i) / 48000.0));

    const auto cleanNoise = ApplyNoiseReduction(noiseOnly, profile, 20.0);
    REQUIRE(cleanNoise.size() == noiseOnly.size());
    const double before = RmsDb(noiseOnly.data() + 4800, noiseOnly.size() - 9600);
    const double after = RmsDb(cleanNoise.data() + 4800, cleanNoise.size() - 9600);
    INFO("noise " << before << " dB -> " << after << " dB");
    CHECK(after < before - 10.0);

    const auto cleanTone = ApplyNoiseReduction(withTone, profile, 20.0);
    const double toneBefore = RmsDb(withTone.data() + 4800, withTone.size() - 9600);
    const double toneAfter = RmsDb(cleanTone.data() + 4800, cleanTone.size() - 9600);
    INFO("tone+noise " << toneBefore << " dB -> " << toneAfter << " dB");
    CHECK(toneAfter > toneBefore - 1.5);   // the wanted signal keeps its level
}

TEST_CASE("Noise reduction passes audio through untouched when off or without a profile", "[audio][nr]") {
    NoiseReducer reducer;
    auto audio = Noise(4096, 0.1f, 5);
    const auto original = audio;
    reducer.Process(audio);                  // disabled, no profile
    CHECK(audio == original);
    reducer.SetEnabled(true);
    reducer.Process(audio);                  // enabled, still no profile
    CHECK(audio == original);
    reducer.SetProfile(std::make_shared<const NoiseProfile>(LearnNoiseProfile(Noise(48000, 0.1f, 6))));
    reducer.SetEnabled(false);
    reducer.Process(audio);                  // profile, but off
    CHECK(audio == original);
}

TEST_CASE("Noise reduction gives the same result whatever the block size", "[audio][nr]") {
    const auto profile = std::make_shared<const NoiseProfile>(LearnNoiseProfile(Noise(48000, 0.05f, 7)));
    const auto input = Noise(20000, 0.05f, 8);

    auto run = [&](size_t block) {
        NoiseReducer reducer;
        reducer.SetProfile(profile);
        reducer.SetDepthDb(15.0);
        reducer.SetEnabled(true);
        std::vector<float> out = input;
        for (size_t pos = 0; pos < out.size(); pos += block) reducer.Process(std::span<float>(out).subspan(pos, std::min(block, out.size() - pos)));
        return out;
    };
    const auto a = run(1024);
    const auto b = run(137);
    REQUIRE(a.size() == b.size());
    for (size_t i = 0; i < a.size(); ++i) REQUIRE(a[i] == b[i]);
}
