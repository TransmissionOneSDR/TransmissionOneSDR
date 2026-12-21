#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>

#include "hl2/wdsp/ps_spectrum.hpp"

using hl2::wdsp::PsSpectrum;
static constexpr double kPi = 3.14159265358979323846;

namespace {
// Two tones exactly on FFT bins (43 and 107 bins above the centre = 1007.8 and 2507.8 Hz), through a cubic amplifier model x*(1 - a|x|^2).
std::vector<std::complex<float>> TwoTone(size_t count, double a) {
    const double fs = 192000.0, bin = fs / PsSpectrum::kFftSize;
    const double f1 = 43 * bin, f2 = 107 * bin;
    std::vector<std::complex<float>> out(count);
    for (size_t i = 0; i < count; ++i) {
        const double t = static_cast<double>(i) / fs;
        std::complex<double> x = 0.2 * std::exp(std::complex<double>(0, 2 * kPi * f1 * t)) + 0.2 * std::exp(std::complex<double>(0, 2 * kPi * f2 * t));
        x *= (1.0 - a * std::norm(x));
        out[i] = std::complex<float>(x);
    }
    return out;
}
}

TEST_CASE("PsSpectrum: no result until a full window has arrived", "[puresignal][spectrum]") {
    PsSpectrum s;
    auto tone = TwoTone(PsSpectrum::kFftSize - 1, 0.0);
    s.Push(tone.data(), tone.size());
    CHECK_FALSE(s.Compute(4));
    s.Push(tone.data(), 1);
    CHECK(s.Compute(4));
}

TEST_CASE("PsSpectrum: a clean two-tone has no measurable products", "[puresignal][spectrum]") {
    PsSpectrum s;
    auto tone = TwoTone(PsSpectrum::kFftSize * 4, 0.0);
    s.Push(tone.data(), tone.size());
    REQUIRE(s.Compute(4));
    const auto r = PsSpectrum::Analyze(s.Db(), s.BinHz());
    REQUIRE(r.valid);
    CHECK_THAT(r.tone1Hz, Catch::Matchers::WithinAbs(43 * s.BinHz(), 1.0));
    CHECK_THAT(r.tone2Hz, Catch::Matchers::WithinAbs(107 * s.BinHz(), 1.0));
    CHECK(r.WorstImd3Dbc() < -80.0);
    CHECK(r.WorstImd5Dbc() < -80.0);
}

TEST_CASE("PsSpectrum: a compressing amplifier shows its third-order products", "[puresignal][spectrum]") {
    PsSpectrum s;
    auto tone = TwoTone(PsSpectrum::kFftSize * 4, 2.0);
    s.Push(tone.data(), tone.size());
    REQUIRE(s.Compute(4));
    const auto r = PsSpectrum::Analyze(s.Db(), s.BinHz());
    REQUIRE(r.valid);
    CHECK(r.WorstImd3Dbc() > -40.0);
    CHECK(r.WorstImd3Dbc() < -15.0);
    // a milder amplifier is cleaner by about twice the dB (the cubic product grows with the cube of the drive)
    PsSpectrum mild;
    auto tone2 = TwoTone(PsSpectrum::kFftSize * 4, 0.5);
    mild.Push(tone2.data(), tone2.size());
    REQUIRE(mild.Compute(4));
    CHECK(PsSpectrum::Analyze(mild.Db(), mild.BinHz()).WorstImd3Dbc() < r.WorstImd3Dbc() - 8.0);
}

TEST_CASE("PsSpectrum: a single tone is not reported as two-tone", "[puresignal][spectrum]") {
    PsSpectrum s;
    std::vector<std::complex<float>> one(PsSpectrum::kFftSize * 2);
    const double bin = 192000.0 / PsSpectrum::kFftSize;
    for (size_t i = 0; i < one.size(); ++i)
        one[i] = std::complex<float>(std::exp(std::complex<double>(0, 2 * kPi * 50 * bin * static_cast<double>(i) / 192000.0)));
    s.Push(one.data(), one.size());
    REQUIRE(s.Compute(2));
    CHECK_FALSE(PsSpectrum::Analyze(s.Db(), s.BinHz()).valid);
}

TEST_CASE("PsSpectrum: Clear forgets old samples", "[puresignal][spectrum]") {
    PsSpectrum s;
    auto tone = TwoTone(PsSpectrum::kFftSize * 2, 0.0);
    s.Push(tone.data(), tone.size());
    REQUIRE(s.Compute(1));
    s.Clear();
    CHECK_FALSE(s.Compute(1));
}

TEST_CASE("PsSpectrum: the receiver's own centre spike, even if stronger than the tones, is ignored", "[puresignal][spectrum]") {
    PsSpectrum s;
    auto tone = TwoTone(PsSpectrum::kFftSize * 4, 0.0);
    for (auto& x : tone) x += std::complex<float>(0.6f, 0.0f);   // a DC offset 3x each tone: a spike at 0 Hz
    s.Push(tone.data(), tone.size());
    REQUIRE(s.Compute(4));
    const auto r = PsSpectrum::Analyze(s.Db(), s.BinHz());
    REQUIRE(r.valid);
    CHECK_THAT(r.tone1Hz, Catch::Matchers::WithinAbs(43 * s.BinHz(), 1.0));
    CHECK_THAT(r.tone2Hz, Catch::Matchers::WithinAbs(107 * s.BinHz(), 1.0));
    CHECK(r.toneLevelDb > -3.0);   // 0 dB is the tones, not the spike
}
