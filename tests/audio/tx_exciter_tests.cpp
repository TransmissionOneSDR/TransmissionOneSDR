#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "hl2/audio/tx_exciter.hpp"
#include "hl2/audio/tx_finishing_chain.hpp"

using namespace hl2::audio;

namespace {

constexpr double kRate = 48000.0;

std::vector<float> Tone(double hz, float level) {
    std::vector<float> out(48000);
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = level * static_cast<float>(std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / kRate));
    return out;
}

/// Level of one frequency over the second half (the filters have settled by then).
double LevelAt(const std::vector<float>& x, double hz) {
    double re = 0.0, im = 0.0;
    for (size_t i = x.size() / 2; i < x.size(); ++i) {
        const double a = 2.0 * std::numbers::pi * hz * static_cast<double>(i) / kRate;
        re += x[i] * std::cos(a);
        im += x[i] * std::sin(a);
    }
    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(x.size() / 2);
}

} // namespace

TEST_CASE("TxExciter with mix at 0 leaves the voice exactly unchanged", "[audio]") {
    TxExciter exciter(kRate);
    exciter.SetMix(0.0);
    const auto in = Tone(2000.0, 0.5f);
    auto out = in;
    exciter.Process(out);
    CHECK(out == in);
}

TEST_CASE("TxExciter adds harmonics above the frequency and leaves low notes alone", "[audio]") {
    TxExciter exciter(kRate);
    auto high = Tone(2000.0, 0.5f);
    exciter.Process(high);
    CHECK(LevelAt(high, 4000.0) > 0.005);
    CHECK(LevelAt(high, 6000.0) > 0.001);

    TxExciter other(kRate);
    auto low = Tone(150.0, 0.5f);
    other.Process(low);
    CHECK(std::abs(LevelAt(low, 150.0) - 0.5) < 0.01);
    CHECK(LevelAt(low, 300.0) < 0.001);
}

TEST_CASE("The finishing chain keeps a full-scale voice inside full scale with the exciter on", "[audio]") {
    TxFinishingChain chain(kRate);
    chain.Exciter().SetMix(1.0);
    chain.Exciter().SetDrive(20.0);
    auto untouched = Tone(2000.0, 1.0f);
    const auto in = untouched;
    chain.Process(untouched);
    CHECK(untouched == in);   // off by default

    chain.SetExciterEnabled(true);
    auto out = in;
    chain.Process(out);
    for (float s : out) REQUIRE(std::abs(s) <= 1.0f);
}
