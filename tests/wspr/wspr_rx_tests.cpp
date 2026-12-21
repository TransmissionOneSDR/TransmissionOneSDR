#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

#include "hl2/wspr/wspr_fec.hpp"
#include "hl2/wspr/wspr_message.hpp"
#include "hl2/wspr/wspr_modulator.hpp"
#include "hl2/wspr/wspr_rx.hpp"
#include "hl2/wspr/wspr_symbols.hpp"
#include "hl2/wspr/wspr_tx.hpp"

using namespace hl2::wspr;

namespace {
std::array<float, 162> ToSigns(const std::array<bool, 162>& bits) {
    std::array<float, 162> out{};
    for (size_t i = 0; i < 162; ++i) out[i] = bits[i] ? 1.0f : -1.0f;
    return out;
}
} // namespace

TEST_CASE("DeinterleaveSoftBits is the literal inverse of BitReverseInterleave", "[wspr]") {
    // A distinct, non-degenerate 162-bit pattern (not all-same-value,
    // which would hide a mapping bug) - alternating with a lone
    // exception, mirroring how wspr_fec_tests.cpp exercises the forward
    // interleaver.
    std::array<bool, 162> original{};
    for (size_t i = 0; i < 162; ++i) original[i] = (i % 3) == 0;

    const std::array<bool, 162> interleaved = BitReverseInterleave(original);
    const std::array<float, 162> deinterleaved = DeinterleaveSoftBits(ToSigns(interleaved));

    for (size_t i = 0; i < 162; ++i) {
        CHECK((deinterleaved[i] > 0.0f) == original[i]);
    }
}

TEST_CASE("DecodeConvolutional recovers a noiseless encode exactly", "[wspr]") {
    WsprMessage msg;
    msg.callsign = "K1JT";
    msg.locator = "FN20";
    msg.powerDbm = 37;
    const auto packed = PackWsprMessage(msg);
    REQUIRE(packed.has_value());

    const std::array<bool, 81> expanded = ExpandTo81Bits(*packed);
    const std::array<bool, 162> encoded = ConvolutionalEncode(expanded);

    // DecodeConvolutional's input is pre-interleave order (ConvolutionalEncode's own direct output order) - no
    // BitReverseInterleave/DeinterleaveSoftBits step belongs in this test; that round trip is covered separately
    // above and in the full-pipeline test below.
    const WsprDecodeResult decoded = DecodeConvolutional(ToSigns(encoded));

    CHECK(decoded.bits == expanded);
}

TEST_CASE("ComputeWsprSoftBits + DeinterleaveSoftBits + DecodeConvolutional recover a known message from real "
          "synthesized audio",
          "[wspr]") {
    WsprMessage msg;
    msg.callsign = "W1AW";
    msg.locator = "FN31";
    msg.powerDbm = 23;
    const auto audio = SynthesizeWsprAudio(msg, 1500.0f, 12000.0f);
    REQUIRE(audio.has_value());

    WsprSyncCandidate sync;
    sync.frequencyHz = 1500.0;
    sync.startTimeSeconds = 0.0;

    const std::array<float, 162> interleavedSoftBits = ComputeWsprSoftBits(*audio, 12000.0, sync);
    const std::array<float, 162> softBits = DeinterleaveSoftBits(interleavedSoftBits);
    const WsprDecodeResult decoded = DecodeConvolutional(softBits);

    std::array<bool, 50> messageBits{};
    for (size_t i = 0; i < 50; ++i) messageBits[i] = decoded.bits[i];
    const auto unpacked = UnpackWsprMessage(messageBits);
    REQUIRE(unpacked.has_value());
    CHECK(unpacked->callsign == "W1AW");
    CHECK(unpacked->locator == "FN31");
    CHECK(unpacked->powerDbm == 23);
}

TEST_CASE("FindWsprSync locates a known transmission's exact frequency and start time", "[wspr]") {
    WsprMessage msg;
    msg.callsign = "K1JT";
    msg.locator = "FN20";
    msg.powerDbm = 37;
    const auto audio = SynthesizeWsprAudio(msg, 1500.0f, 12000.0f);
    REQUIRE(audio.has_value());

    const auto sync = FindWsprSync(*audio, 12000.0, 1498.0, 1502.0, 1.0, 0.0, 0.2, 0.1);
    REQUIRE(sync.has_value());
    CHECK(sync->frequencyHz == 1500.0);
    CHECK(sync->startTimeSeconds == 0.0);
}

TEST_CASE("FindWsprSync returns nullopt when there isn't enough audio for one full transmission", "[wspr]") {
    const std::vector<float> tooShort(1000, 0.0f);
    CHECK(!FindWsprSync(tooShort, 12000.0, 1498.0, 1502.0, 1.0, 0.0, 0.2, 0.1).has_value());
}

TEST_CASE("DecodeWsprAudio runs the full RX pipeline end-to-end on real synthesized audio", "[wspr]") {
    WsprMessage msg;
    msg.callsign = "K9AN";
    msg.locator = "EN50";
    msg.powerDbm = 30;
    const auto audio = SynthesizeWsprAudio(msg, 1500.0f, 12000.0f);
    REQUIRE(audio.has_value());

    const auto decoded =
        DecodeWsprAudio(*audio, 12000.0, /*freqMinHz=*/1498.0, /*freqMaxHz=*/1502.0, /*freqStepHz=*/1.0,
                         /*expectedStartSeconds=*/0.0, /*timeSearchSeconds=*/0.2, /*timeStepSeconds=*/0.1);
    REQUIRE(decoded.has_value());
    CHECK(decoded->callsign == "K9AN");
    CHECK(decoded->locator == "EN50");
    CHECK(decoded->powerDbm == 30);
}

TEST_CASE("ComputeWsprSnrAndDrift reports a much higher SNR for a clean signal than a heavily noised one",
          "[wspr]") {
    // Not a calibration test (this estimate is original, not verified
    // against wsprd's own exact numbers - see wspr_rx.hpp's own
    // remarks) - just confirms the estimate actually responds to real
    // signal quality in the right direction, which a synthetic
    // known-noise-level test can verify without needing to match any
    // external reference value.
    WsprMessage msg;
    msg.callsign = "K1JT";
    msg.locator = "FN20";
    msg.powerDbm = 37;
    const auto transmission = SynthesizeWsprAudio(msg, 1500.0f, 12000.0f);
    REQUIRE(transmission.has_value());

    auto addNoise = [](std::vector<float> audio, float amplitude, unsigned seed) {
        std::mt19937 rng(seed);
        std::normal_distribution<float> noise(0.0f, amplitude);
        for (float& s : audio) s += noise(rng);
        return audio;
    };

    const auto clean = *transmission;
    const auto noisy = addNoise(*transmission, 2.0f, 7); // noise amplitude well above the unit-amplitude tone

    const auto cleanSync = FindWsprSync(clean, 12000.0, 1498.0, 1502.0, 1.0, 0.0, 0.2, 0.1);
    const auto noisySync = FindWsprSync(noisy, 12000.0, 1498.0, 1502.0, 1.0, 0.0, 0.2, 0.1);
    REQUIRE(cleanSync.has_value());
    REQUIRE(noisySync.has_value());

    const auto cleanSnr = ComputeWsprSnrAndDrift(clean, 12000.0, *cleanSync);
    const auto noisySnr = ComputeWsprSnrAndDrift(noisy, 12000.0, *noisySync);
    CHECK(cleanSnr.snrDb > noisySnr.snrDb);
    CHECK(cleanSnr.snrDb > 0.0); // the clean case should read as a clear, present signal
}

TEST_CASE("ComputeWsprSnrAndDrift reports near-zero drift for a signal with none", "[wspr]") {
    WsprMessage msg;
    msg.callsign = "K1JT";
    msg.locator = "FN20";
    msg.powerDbm = 37;
    const auto transmission = SynthesizeWsprAudio(msg, 1500.0f, 12000.0f);
    REQUIRE(transmission.has_value());

    const auto sync = FindWsprSync(*transmission, 12000.0, 1498.0, 1502.0, 1.0, 0.0, 0.2, 0.1);
    REQUIRE(sync.has_value());
    const auto result = ComputeWsprSnrAndDrift(*transmission, 12000.0, *sync);
    // GenerateWsprAudio has no drift by construction - a small allowance
    // for the per-half search's own 0.05 Hz step quantization.
    CHECK(std::abs(result.driftHz) < 0.3);
}
