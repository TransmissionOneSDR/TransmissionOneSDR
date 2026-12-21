#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

#include "hl2/audio/roger_beep.hpp"

using namespace hl2::audio;

TEST_CASE("Every roger beep style makes a short, quiet-edged tone no louder than the chosen level", "[audio][roger]") {
    for (int s = 0; s < kRogerBeepStyleCount; ++s) {
        const auto beep = SynthesizeRogerBeep(static_cast<RogerBeepStyle>(s), 1000.0, 0.4, 48000);
        INFO("style " << s);
        REQUIRE(beep.size() > 48000 / 20);  // longer than 50 ms
        REQUIRE(beep.size() < 48000);       // shorter than a second
        float peak = 0.0f;
        for (float v : beep) peak = std::max(peak, std::abs(v));
        REQUIRE(peak > 0.3f);
        REQUIRE(peak <= 0.4f + 1e-4f);
        // Starts with a pause and ends on a ramp, so keying the beep cannot click.
        REQUIRE(std::abs(beep.front()) < 1e-6f);
        REQUIRE(std::abs(beep.back()) < 0.02f);
    }
}

TEST_CASE("Roger beep level and pitch are clamped to sane values", "[audio][roger]") {
    const auto loud = SynthesizeRogerBeep(RogerBeepStyle::Classic, 50.0, 5.0, 48000);
    float peak = 0.0f;
    for (float v : loud) peak = std::max(peak, std::abs(v));
    REQUIRE(peak <= 1.0f + 1e-4f);
    // Pitch below the floor is raised to 300 Hz: count zero crossings of the tone part (150 ms) - about 2 * 300 * 0.15 = 90.
    int crossings = 0;
    for (size_t i = 1; i < loud.size(); ++i) crossings += (loud[i - 1] < 0.0f) != (loud[i] < 0.0f);
    REQUIRE(crossings > 60);
    REQUIRE(crossings < 120);
}

TEST_CASE("Quindar tone ignores the pitch setting", "[audio][roger]") {
    const auto a = SynthesizeRogerBeep(RogerBeepStyle::Quindar, 500.0, 0.3, 48000);
    const auto b = SynthesizeRogerBeep(RogerBeepStyle::Quindar, 2000.0, 0.3, 48000);
    REQUIRE(a == b);
}
