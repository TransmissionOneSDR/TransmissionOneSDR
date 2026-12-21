#include "hl2/audio/band_level_meter.hpp"

#include <cmath>
#include <numbers>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using namespace hl2::audio;

namespace {
const std::vector<double> kBands = {32, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
std::vector<float> Sine(double freqHz, size_t count, float amp = 0.5f) {
    std::vector<float> out(count);
    for (size_t i = 0; i < count; i++) out[i] = amp * static_cast<float>(std::sin(2.0 * std::numbers::pi * freqHz * static_cast<double>(i) / 48000.0));
    return out;
}
} // namespace

TEST_CASE("The band level meter shows a tone in its own band and little elsewhere", "[audio][bandlevel]") {
    BandLevelMeter meter(48000.0, kBands);
    const auto tone = Sine(1000.0, 48000);
    for (size_t i = 0; i + 960 <= tone.size(); i += 960) meter.Process(std::span<const float>(tone).subspan(i, 960));
    const auto levels = meter.LevelsDb();
    REQUIRE(levels.size() == 10);
    const double at1k = levels[5];
    CHECK(at1k > -18.0);   // a 0.5 amplitude tone is about -9 dBFS; the meter reads a few dB under that
    for (size_t b = 0; b < levels.size(); ++b) {
        if (b == 5) continue;
        const bool neighbour = b == 4 || b == 6;   // the bands an octave either side overlap a little
        CHECK(levels[b] < at1k - (neighbour ? 6.0 : 12.0));
    }
}

TEST_CASE("The band level meter reads very low for silence and falls away after the audio stops", "[audio][bandlevel]") {
    BandLevelMeter meter(48000.0, kBands);
    const std::vector<float> silence(960, 0.0f);
    meter.Process(silence);
    for (double db : meter.LevelsDb()) CHECK(db < -80.0);

    const auto tone = Sine(500.0, 9600);
    for (size_t i = 0; i + 960 <= tone.size(); i += 960) meter.Process(std::span<const float>(tone).subspan(i, 960));
    const double loud = meter.LevelsDb()[4];
    for (int i = 0; i < 50; ++i) meter.Process(silence);   // 1 second of silence
    CHECK(meter.LevelsDb()[4] < loud - 20.0);
}
