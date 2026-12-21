#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <random>
#include <vector>

#include "hl2/audio/tx_mic_checks.hpp"

using namespace hl2::audio;

namespace {

constexpr double kRate = 48000.0;

struct Talk {
    double echoSeconds = 0.1;
    float bass = 0.05f;    // 150 Hz part
    float middle = 0.15f;  // 1 kHz part
    float thump = 0.0f;    // 35 Hz burst at the start of each word
};

// Eight "words" of 0.4 s, each followed by 0.8 s in which it dies away as a room would let it.
std::vector<float> Words(const Talk& talk) {
    std::mt19937 rng(3);
    std::normal_distribution<float> hiss(0.0f, 0.0002f);
    std::vector<float> out;
    for (int word = 0; word < 8; ++word) {
        for (int i = 0; i < static_cast<int>(1.2 * kRate); ++i) {
            const double t = i / kRate;
            const double fall = t < 0.4 ? 1.0 : std::pow(10.0, -3.0 * (t - 0.4) / talk.echoSeconds);
            const double w = 2.0 * std::numbers::pi * t;
            double v = fall * (talk.bass * std::sin(w * 150.0) + talk.middle * std::sin(w * 1000.0));
            if (t < 0.06) v += talk.thump * std::sin(w * 35.0);
            out.push_back(static_cast<float>(v) + hiss(rng));
        }
    }
    return out;
}

} // namespace

TEST_CASE("A dry, well-placed microphone gets the all-clear", "[micchecks]") {
    const auto checks = CheckMicSetup(Words({}), {}, kRate);
    INFO("echo " << checks.echoSeconds << " s, tilt " << checks.bassTiltDb << " dB, pops " << checks.pops);
    CHECK_FALSE(checks.lively);
    CHECK_FALSE(checks.popping);
    CHECK_FALSE(checks.tooClose);
    CHECK_FALSE(checks.tooFar);
    REQUIRE(MicSetupAdvice(checks).size() == 1);
}

TEST_CASE("A ringing room is noticed and its time is about right", "[micchecks]") {
    const auto checks = CheckMicSetup(Words({.echoSeconds = 0.8}), {}, kRate);
    INFO("echo " << checks.echoSeconds << " s");
    CHECK(checks.lively);
    CHECK(checks.echoSeconds > 0.65);
    CHECK(checks.echoSeconds < 0.95);
}

TEST_CASE("A boomy voice and popping are each noticed", "[micchecks]") {
    const auto boomy = CheckMicSetup(Words({.bass = 0.3f, .middle = 0.05f}), {}, kRate);
    INFO("tilt " << boomy.bassTiltDb << " dB");
    CHECK(boomy.tooClose);
    CHECK_FALSE(boomy.popping);
    const auto pops = CheckMicSetup(Words({.thump = 0.5f}), {}, kRate);
    INFO("pops " << pops.pops);
    CHECK(pops.popping);
    CHECK_FALSE(pops.tooClose);
}

TEST_CASE("Silence is not judged", "[micchecks]") {
    const std::vector<float> quiet(96000, 0.0f);
    CHECK(MicSetupAdvice(CheckMicSetup(quiet, {}, kRate)).empty());
    CHECK(MicSetupAdvice(CheckMicSetup({}, {}, kRate)).empty());
}
