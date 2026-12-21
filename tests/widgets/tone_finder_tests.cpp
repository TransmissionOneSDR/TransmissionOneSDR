// Zero beat's tone finder (2026-11-29): accuracy to about a hertz, keyed Morse, the stronger of two, noise and silence.
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "tone_finder.hpp"

using namespace hl2::gui;

namespace {
std::vector<float> Audio(std::vector<std::pair<double, double>> tones, double noise, bool keyed = false, std::size_t count = 48000) {
    std::mt19937 random(12345);
    std::normal_distribution<double> hiss(0.0, 1.0);
    std::vector<float> out(count);
    for (std::size_t i = 0; i < count; ++i) {
        double v = noise * hiss(random);
        const bool on = !keyed || (i / 3000) % 3 != 2;   // dashes with gaps, about 60 ms elements
        for (const auto& [hz, level] : tones) v += on ? level * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / 48000.0) : 0.0;
        out[i] = static_cast<float>(v);
    }
    return out;
}
}  // namespace

TEST_CASE("Zero beat finds a tone to about a hertz, in noise and when keyed", "[tonefinder]") {
    for (const double hz : {412.3, 600.0, 601.7, 745.5}) {
        for (const bool keyed : {false, true}) {
            const auto found = FindStrongestTone(Audio({{hz, 0.2}}, 0.02, keyed), 48000.0, 350.0, 850.0);
            INFO(hz << " Hz keyed " << keyed << " got " << (found ? found->hz : -1.0));
            REQUIRE(found);
            CHECK(std::abs(found->hz - hz) < 1.5);
        }
    }
}

TEST_CASE("Zero beat takes the stronger tone and ignores what is outside the passband", "[tonefinder]") {
    const auto two = FindStrongestTone(Audio({{500.0, 0.05}, {700.0, 0.2}}, 0.005), 48000.0, 350.0, 850.0);
    REQUIRE(two);
    CHECK(std::abs(two->hz - 700.0) < 1.5);
    const auto inside = FindStrongestTone(Audio({{1500.0, 0.5}, {550.0, 0.05}}, 0.002), 48000.0, 350.0, 850.0);
    REQUIRE(inside);
    CHECK(std::abs(inside->hz - 550.0) < 1.5);
}

TEST_CASE("Zero beat says nothing for noise, silence, too little audio or an empty range", "[tonefinder]") {
    CHECK_FALSE(FindStrongestTone(Audio({}, 0.1), 48000.0, 350.0, 850.0));
    CHECK_FALSE(FindStrongestTone(std::vector<float>(48000, 0.0f), 48000.0, 350.0, 850.0));
    CHECK_FALSE(FindStrongestTone(Audio({{600.0, 0.2}}, 0.01, false, 1000), 48000.0, 350.0, 850.0));
    CHECK_FALSE(FindStrongestTone(Audio({{600.0, 0.2}}, 0.01), 48000.0, 600.0, 605.0));
    CHECK_FALSE(FindStrongestTone(Audio({{862.0, 0.5}}, 0.001), 48000.0, 350.0, 850.0));   // just outside: its skirt is not a signal
}

TEST_CASE("Zero beat moves the dial the right way on each sideband", "[tonefinder]") {
    CHECK(ZeroBeatDialHz(7030000.0, 700.0, 600.0, true) == 7030100.0);    // CW-U: dial up lowers the note
    CHECK(ZeroBeatDialHz(7030000.0, 500.0, 600.0, true) == 7029900.0);
    CHECK(ZeroBeatDialHz(7030000.0, 700.0, 600.0, false) == 7029900.0);   // CW-L: the other way
}
