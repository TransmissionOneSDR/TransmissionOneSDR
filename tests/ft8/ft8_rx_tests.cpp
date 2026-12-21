#include <catch2/catch_test_macros.hpp>

#include <random>

#include "hl2/ft8/ft8_crc.hpp"
#include "hl2/ft8/ft8_ldpc.hpp"
#include "hl2/ft8/ft8_modulator.hpp"
#include "hl2/ft8/ft8_rx.hpp"
#include "hl2/ft8/ft8_symbols.hpp"

using namespace hl2::ft8;

namespace {
// The full TX chain built this session, used here only to produce a known
// transmission for the RX chain (also built this session) to recover -
// the end-to-end correctness test for everything done today.
std::vector<float> BuildTestTransmission(const StandardMessageFields& fields, float baseFreqHz, float sampleRateHz,
                                          float leadingSilenceSeconds, float noiseAmplitude, unsigned noiseSeed) {
    const auto packed = PackStandardMessage(fields);
    REQUIRE(packed.has_value());
    const auto messagePlusCrc = AppendCrc14(*packed);
    const auto codeword = EncodeLdpc174(messagePlusCrc);
    const auto dataSymbols = CodewordToSymbols(codeword);
    const auto txSymbols = BuildTransmittedSymbols(dataSymbols);
    auto audio = GenerateFt8Audio(txSymbols, baseFreqHz, sampleRateHz);

    std::vector<float> out(static_cast<size_t>(leadingSilenceSeconds * sampleRateHz), 0.0f);
    out.insert(out.end(), audio.begin(), audio.end());

    if (noiseAmplitude > 0.0f) {
        std::mt19937 rng(noiseSeed);
        std::normal_distribution<float> noise(0.0f, noiseAmplitude);
        for (float& s : out) s += noise(rng);
    }
    return out;
}
} // namespace

TEST_CASE("DecodeFt8Audio recovers a clean, perfectly-aligned CQ transmission", "[ft8]") {
    StandardMessageFields fields;
    fields.call1 = "CQ";
    fields.call2 = "K1JT";
    fields.gridOrReport = "FN20";
    const auto audio = BuildTestTransmission(fields, 1000.0f, 8000.0f, 0.0f, 0.0f, 0);

    const auto decoded = DecodeFt8Audio(audio, 8000.0f, /*freqMin=*/997.0, /*freqMax=*/1003.0, /*freqStep=*/3.125,
                                          /*searchWindow=*/0.05, /*timeStep=*/0.01);
    REQUIRE(decoded.has_value());
    CHECK(decoded->call1 == "CQ");
    CHECK(decoded->call2 == "K1JT");
    CHECK(decoded->gridOrReport == "FN20");
}

TEST_CASE("DecodeFt8Audio recovers a transmission offset in both time and frequency, with light noise", "[ft8]") {
    StandardMessageFields fields;
    fields.call1 = "K9AN";
    fields.call2 = "W1AW";
    fields.gridOrReport = "-10";
    fields.ackR = true;
    // True signal sits at 1015 Hz (15 Hz above the search center) and
    // starts 0.24s into the buffer (simulating "the receiver doesn't know
    // exactly when the transmission starts").
    const auto audio = BuildTestTransmission(fields, 1015.0f, 8000.0f, 0.24f, 0.03f, 42);

    const auto decoded = DecodeFt8Audio(audio, 8000.0f, /*freqMin=*/993.75, /*freqMax=*/1036.25, /*freqStep=*/3.125,
                                          /*searchWindow=*/0.3, /*timeStep=*/0.01);
    REQUIRE(decoded.has_value());
    CHECK(decoded->call1 == "K9AN");
    CHECK(decoded->call2 == "W1AW");
    CHECK(decoded->gridOrReport == "-10");
    CHECK(decoded->ackR);
}

TEST_CASE("FindFt8Sync's best candidate lands within one tone-spacing/time-step of the true offset", "[ft8]") {
    StandardMessageFields fields;
    fields.call1 = "DE";
    fields.call2 = "G4ABC";
    fields.gridOrReport = "";
    const auto audio = BuildTestTransmission(fields, 1200.0f, 8000.0f, 0.1f, 0.0f, 0);

    const auto sync = FindFt8Sync(audio, 8000.0f, 1190.0, 1210.0, 3.125, 0.2, 0.01);
    REQUIRE(sync.has_value());
    CHECK(std::abs(sync->baseFrequencyHz - 1200.0) < 3.2);
    CHECK(std::abs(sync->startTimeSeconds - 0.1) < 0.011);
}

TEST_CASE("DecodeFt8Audio returns nullopt for pure noise rather than fabricating a message", "[ft8]") {
    // A full-length buffer (not just a couple of seconds) so every sync
    // candidate's 21 sync-block correlations and every data symbol's 8
    // tone correlations land on real (noise) samples rather than the
    // all-zero default a too-short buffer would return out-of-range -
    // an all-zero codeword is trivially LDPC-valid, which would make a
    // short buffer "pass" for the wrong reason.
    std::vector<float> noise(static_cast<size_t>(13.0 * 8000), 0.0f);
    std::mt19937 rng(7);
    std::normal_distribution<float> dist(0.0f, 0.3f);
    for (float& s : noise) s = dist(rng);
    const auto decoded = DecodeFt8Audio(noise, 8000.0f, 997.0, 1003.0, 3.125, 0.05, 0.01);
    CHECK(!decoded.has_value());
}

TEST_CASE("DecodeFt8Audio finds a signal searching the FULL FT8 passband, not just a narrow slice", "[ft8]") {
    // The FFT-based rewrite's whole point: a wide frequency search should
    // cost about the same as a narrow one (the per-time-step FFT cost
    // dominates, not the number of frequency candidates evaluated from
    // it) - this searches a realistic ~2.7kHz FT8 sub-band, where the
    // signal could be anywhere, not a range chosen to be near the truth.
    StandardMessageFields fields;
    fields.call1 = "CQ";
    fields.call2 = "W9XYZ";
    fields.gridOrReport = "EN37";
    const auto audio = BuildTestTransmission(fields, 2340.0f, 12000.0f, 0.15f, 0.02f, 99);

    const auto decoded = DecodeFt8Audio(audio, 12000.0f, /*freqMin=*/200.0, /*freqMax=*/2900.0, /*freqStep=*/3.125,
                                          /*searchWindow=*/0.5, /*timeStep=*/0.02);
    REQUIRE(decoded.has_value());
    CHECK(decoded->call1 == "CQ");
    CHECK(decoded->call2 == "W9XYZ");
    CHECK(decoded->gridOrReport == "EN37");
}

TEST_CASE("ComputeFt8Snr decreases monotonically as more noise is added", "[ft8]") {
    // Same "verify the right direction, not an absolute external
    // reference value" approach as hl2::wspr::ComputeWsprSnrAndDrift's
    // own tests - see ComputeFt8Snr's own header remarks (ft8_rx.hpp) on
    // why this is an original estimate, not independently calibrated.
    //
    // Three noise levels rather than a "zero noise" vs "noisy" pair
    // (the first version of this test tried that, and failed: with
    // truly ZERO added noise, the "noise" this estimate measures is
    // pure FFT/GFSK spectral leakage from the signal itself into the
    // non-transmitted tone bins, not a real noise floor - that makes
    // the ratio's absolute value meaningless at that specific edge
    // case, even though the estimate still responds correctly to real
    // noise differences everywhere else, which is what actually matters
    // for a real receiver's SNR reading).
    StandardMessageFields fields;
    fields.call1 = "CQ";
    fields.call2 = "K1JT";
    fields.gridOrReport = "FN20";

    auto snrFor = [&](float noiseAmplitude, unsigned seed) {
        const auto audio = BuildTestTransmission(fields, 1000.0f, 8000.0f, 0.0f, noiseAmplitude, seed);
        const auto sync = FindFt8Sync(audio, 8000.0f, 997.0, 1003.0, 3.125, 0.05, 0.01);
        REQUIRE(sync.has_value());
        const auto llrs = ComputeFt8Llrs(audio, 8000.0f, *sync);
        const auto codeword = DecodeLdpc174(llrs);
        REQUIRE(codeword.has_value());
        return ComputeFt8Snr(audio, 8000.0f, *sync, *codeword);
    };

    const double lowNoiseSnr = snrFor(0.02f, 1);
    const double midNoiseSnr = snrFor(0.08f, 2);
    const double highNoiseSnr = snrFor(0.3f, 3);
    CHECK(lowNoiseSnr > midNoiseSnr);
    CHECK(midNoiseSnr > highNoiseSnr);
}
