#include <catch2/catch_test_macros.hpp>

#include <random>

#include "hl2/ft8/ft4_rx.hpp"
#include "hl2/ft8/ft8_ldpc.hpp"
#include "hl2/ft8/ft8_qso.hpp"

using namespace hl2::ft8;

namespace {
std::vector<float> BuildFt4TestTransmission(const StandardMessageFields& fields, float baseFreqHz, float sampleRateHz,
                                              float leadingSilenceSeconds, float noiseAmplitude, unsigned noiseSeed) {
    const auto audio = SynthesizeFt4MessageAudio(fields, baseFreqHz, sampleRateHz);
    REQUIRE(audio.has_value());

    std::vector<float> out(static_cast<size_t>(leadingSilenceSeconds * sampleRateHz), 0.0f);
    out.insert(out.end(), audio->begin(), audio->end());

    if (noiseAmplitude > 0.0f) {
        std::mt19937 rng(noiseSeed);
        std::normal_distribution<float> noise(0.0f, noiseAmplitude);
        for (float& s : out) s += noise(rng);
    }
    return out;
}
} // namespace

TEST_CASE("DecodeFt4Audio recovers a clean, perfectly-aligned CQ transmission", "[ft4]") {
    StandardMessageFields fields;
    fields.call1 = "CQ";
    fields.call2 = "K1JT";
    fields.gridOrReport = "FN20";
    const auto audio = BuildFt4TestTransmission(fields, 1000.0f, 8000.0f, 0.0f, 0.0f, 0);

    const auto decoded = DecodeFt4Audio(audio, 8000.0f, 997.0, 1003.0, 3.125, 0.05, 0.005);
    REQUIRE(decoded.has_value());
    CHECK(decoded->call1 == "CQ");
    CHECK(decoded->call2 == "K1JT");
    CHECK(decoded->gridOrReport == "FN20");
}

TEST_CASE("DecodeFt4Audio recovers a transmission offset in time/frequency, with light noise", "[ft4]") {
    StandardMessageFields fields;
    fields.call1 = "K9AN";
    fields.call2 = "W1AW";
    fields.gridOrReport = "-10";
    fields.ackR = true;
    const auto audio = BuildFt4TestTransmission(fields, 1015.0f, 8000.0f, 0.1f, 0.03f, 42);

    const auto decoded = DecodeFt4Audio(audio, 8000.0f, 993.75, 1036.25, 3.125, 0.2, 0.005);
    REQUIRE(decoded.has_value());
    CHECK(decoded->call1 == "K9AN");
    CHECK(decoded->call2 == "W1AW");
    CHECK(decoded->gridOrReport == "-10");
    CHECK(decoded->ackR);
}

TEST_CASE("DecodeFt4Audio finds a signal across the full FT4 passband", "[ft4]") {
    StandardMessageFields fields;
    fields.call1 = "DE";
    fields.call2 = "G4ABC";
    fields.gridOrReport = "";
    const auto audio = BuildFt4TestTransmission(fields, 2340.0f, 12000.0f, 0.1f, 0.0f, 0);

    const auto decoded = DecodeFt4Audio(audio, 12000.0f, 200.0, 2900.0, 3.125, 0.2, 0.005);
    REQUIRE(decoded.has_value());
    CHECK(decoded->call1 == "DE");
    CHECK(decoded->call2 == "G4ABC");
}

TEST_CASE("DecodeFt4Audio returns nullopt for pure noise rather than fabricating a message", "[ft4]") {
    // FT4's own full transmission is only 105*0.048 = 5.04s, much shorter
    // than FT8's - still generous padding so no sync candidate's window
    // runs off the end of the buffer (see ft8_rx_tests.cpp's own remarks
    // on why that matters: an all-zero codeword is trivially LDPC-valid).
    std::vector<float> noise(static_cast<size_t>(6.0 * 8000), 0.0f);
    std::mt19937 rng(7);
    std::normal_distribution<float> dist(0.0f, 0.3f);
    for (float& s : noise) s = dist(rng);
    const auto decoded = DecodeFt4Audio(noise, 8000.0f, 997.0, 1003.0, 3.125, 0.05, 0.005);
    CHECK(!decoded.has_value());
}

TEST_CASE("ComputeFt4Snr decreases monotonically as more noise is added", "[ft4]") {
    // Same approach as ComputeFt8Snr's own identical test (ft8_rx_tests.cpp)
    // - see that test's own remarks on why three noise levels rather than
    // a "zero noise" vs "noisy" pair.
    StandardMessageFields fields;
    fields.call1 = "CQ";
    fields.call2 = "K1JT";
    fields.gridOrReport = "FN20";

    auto snrFor = [&](float noiseAmplitude, unsigned seed) {
        const auto audio = BuildFt4TestTransmission(fields, 1000.0f, 8000.0f, 0.0f, noiseAmplitude, seed);
        const auto sync = FindFt4Sync(audio, 8000.0f, 997.0, 1003.0, 3.125, 0.05, 0.005);
        REQUIRE(sync.has_value());
        const auto llrs = ComputeFt4Llrs(audio, 8000.0f, *sync);
        const auto codeword = DecodeLdpc174(llrs);
        REQUIRE(codeword.has_value());
        return ComputeFt4Snr(audio, 8000.0f, *sync, *codeword);
    };

    const double lowNoiseSnr = snrFor(0.02f, 1);
    const double midNoiseSnr = snrFor(0.08f, 2);
    const double highNoiseSnr = snrFor(0.3f, 3);
    CHECK(lowNoiseSnr > midNoiseSnr);
    CHECK(midNoiseSnr > highNoiseSnr);
}
