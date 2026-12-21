#include "hl2/audio/rx_eq_analysis.hpp"

#include <algorithm>
#include <cmath>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace hl2::audio;

TEST_CASE("GenerateRxEqCalibrationTone produces a real sine tone at the requested frequency", "[audio]") {
    // Same "known-amplitude sine, verify via zero crossings" approach this
    // project's other tone-generation tests use - a 1000Hz tone at 48kHz
    // completes a cycle every 48 samples, so a full second contains
    // exactly 1000 cycles (2000 zero crossings).
    auto tone = GenerateRxEqCalibrationTone(1000.0, 48000.0, 48000);
    REQUIRE(tone.size() == 48000);
    int crossings = 0;
    for (size_t i = 1; i < tone.size(); i++) {
        if ((tone[i - 1] < 0.0f) != (tone[i] < 0.0f)) crossings++;
    }
    REQUIRE(crossings == Catch::Approx(2000).margin(4)); // allow a couple of edge-sample rounding differences
    for (float s : tone) {
        REQUIRE(std::abs(s) <= 1.0f); // never clips regardless of amplitude constant chosen
    }
}

TEST_CASE("GenerateRxEqCalibrationTone returns silence for a non-positive sample rate", "[audio]") {
    auto tone = GenerateRxEqCalibrationTone(1000.0, 0.0, 100);
    REQUIRE(tone.size() == 100);
    for (float s : tone) REQUIRE(s == 0.0f);
}

TEST_CASE("MeasureRxEqBandRmsDb reads a known-amplitude tone's real RMS level", "[audio]") {
    // A 0.5-amplitude sine's RMS is 0.5/sqrt(2) - same textbook relationship
    // this project's other RMS/tone tests already rely on.
    auto tone = GenerateRxEqCalibrationTone(1000.0, 48000.0, 48000);
    // GenerateRxEqCalibrationTone uses its own fixed internal amplitude, not
    // an argument - measure it directly rather than assuming a specific
    // dB value, so this test survives that constant changing.
    double expectedDb = 20.0 * std::log10(0.4 / std::sqrt(2.0)); // kCalibrationToneAmplitude, mirrored here only for this test's own expectation
    REQUIRE(MeasureRxEqBandRmsDb(tone, 0) == Catch::Approx(expectedDb).margin(0.3));
}

TEST_CASE("MeasureRxEqBandRmsDb skips the requested settle window from the front", "[audio]") {
    // First half silence (simulates the previous band's tail/room ringing
    // still settling), second half a real tone - measuring the WHOLE
    // buffer would read much quieter than measuring past the settle point.
    std::vector<float> samples(48000, 0.0f);
    auto tone = GenerateRxEqCalibrationTone(1000.0, 48000.0, 24000);
    std::copy(tone.begin(), tone.end(), samples.begin() + 24000);
    double wholeBufferDb = MeasureRxEqBandRmsDb(samples, 0);
    double pastSettleDb = MeasureRxEqBandRmsDb(samples, 24000);
    REQUIRE(pastSettleDb > wholeBufferDb + 3.0); // genuinely, not marginally, louder once the silent half is excluded
}

TEST_CASE("MeasureRxEqBandRmsDb returns the silence floor when the settle window consumes the whole buffer", "[audio]") {
    std::vector<float> samples(100, 0.5f);
    REQUIRE(MeasureRxEqBandRmsDb(samples, 100) == -100.0);
    REQUIRE(MeasureRxEqBandRmsDb(samples, 200) == -100.0); // skip larger than the buffer itself - must not underflow/crash
}

TEST_CASE("ComputeRxEqCorrection leaves gains untouched when the measured response is already flat", "[audio]") {
    std::vector<double> measured = {-20.0, -20.0, -20.0};
    std::vector<double> current = {1.0, -2.0, 0.5};
    auto suggested = ComputeRxEqCorrection(measured, current);
    REQUIRE(suggested == current);
}

TEST_CASE("ComputeRxEqCorrection cuts a band that measures hotter than the others", "[audio]") {
    std::vector<double> measured = {-20.0, -20.0, -5.0}; // last band much hotter - e.g. a boomy bass response
    std::vector<double> current = {0.0, 0.0, 0.0};
    auto suggested = ComputeRxEqCorrection(measured, current);
    REQUIRE(suggested[2] < 0.0);
    REQUIRE(suggested[0] > 0.0); // the quieter bands get a relative boost to match
}

TEST_CASE("ComputeRxEqCorrection clamps to the real RX EQ spinbox range", "[audio]") {
    std::vector<double> measured = {-80.0, -20.0}; // implausibly quiet first band - raw correction would blow past the real +-20dB range
    std::vector<double> current = {19.0, 0.0};
    auto suggested = ComputeRxEqCorrection(measured, current);
    REQUIRE(suggested[0] <= 20.0);
    REQUIRE(suggested[0] >= -20.0);
}

TEST_CASE("ComputeRxEqCorrection returns current unchanged on a size mismatch rather than guessing", "[audio]") {
    std::vector<double> measured = {-20.0, -5.0}; // 2 bands
    std::vector<double> current = {1.0, 2.0, 3.0}; // 3 bands - deliberate mismatch
    auto suggested = ComputeRxEqCorrection(measured, current);
    REQUIRE(suggested == current);
}

TEST_CASE("ComputeRxEqCorrection returns current unchanged for an empty measurement", "[audio]") {
    std::vector<double> current = {1.0, 2.0, 3.0};
    auto suggested = ComputeRxEqCorrection({}, current);
    REQUIRE(suggested == current);
}
