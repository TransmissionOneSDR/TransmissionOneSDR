#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <vector>

#include "hl2/freedv/freedv_modem.hpp"

using namespace hl2::freedv;

namespace {
// A synthetic "speech-like" signal - a few harmonically related tones with
// slow amplitude modulation, not a pure single sine. codec2's vocoder is
// tuned for actual voice, but FreeDV's MODEM sync/SNR (what these tests
// actually assert on) depends on the modem waveform layer, not on the
// underlying content being intelligible speech - any non-trivial,
// non-silent input frame is enough to exercise the full encode/decode
// pipeline honestly.
std::vector<float> MakeSpeechLike(int rateHz, double durationSec) {
    int n = static_cast<int>(rateHz * durationSec);
    std::vector<float> out(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        double t = static_cast<double>(i) / rateHz;
        double envelope = 0.6 + 0.4 * std::sin(2.0 * std::numbers::pi * 3.0 * t); // slow 3Hz amplitude wobble
        double sample = 0.5 * std::sin(2.0 * std::numbers::pi * 220.0 * t)
                      + 0.3 * std::sin(2.0 * std::numbers::pi * 440.0 * t)
                      + 0.2 * std::sin(2.0 * std::numbers::pi * 880.0 * t);
        out[static_cast<size_t>(i)] = static_cast<float>(envelope * sample * 0.7);
    }
    return out;
}

// Feeds `input` through `encoder` in fixed-size blocks, returning all
// emitted modem audio concatenated - encoder output is bursty (see
// FreeDvEncoder::Process's own remarks), so this just drains whatever
// each call happens to produce.
std::vector<float> EncodeInBlocks(FreeDvEncoder& encoder, const std::vector<float>& input, size_t blockSize) {
    std::vector<float> modem;
    size_t offset = 0;
    while (offset < input.size()) {
        size_t n = std::min(blockSize, input.size() - offset);
        std::span<const float> block(input.data() + offset, n);
        encoder.Process(block, modem);
        offset += n;
    }
    return modem;
}

size_t DecodeInBlocks(FreeDvDecoder& decoder, const std::vector<float>& modem, size_t blockSize, std::vector<float>* speechOut = nullptr) {
    std::vector<float> speech;
    size_t offset = 0;
    while (offset < modem.size()) {
        size_t n = std::min(blockSize, modem.size() - offset);
        std::span<const float> block(modem.data() + offset, n);
        decoder.Process(block, speech);
        offset += n;
    }
    if (speechOut) *speechOut = speech;
    return speech.size();
}
} // namespace

TEST_CASE("FreeDvEncoder/FreeDvDecoder report codec2's real 8kHz rates, not hardcoded", "[freedv][modem]") {
    FreeDvEncoder enc;
    FreeDvDecoder dec;
    REQUIRE(enc.ModemSampleRate() == 8000);
    REQUIRE(enc.SpeechSampleRate() == 8000);
    // Decoder doesn't expose the same accessors (see freedv_modem.hpp) -
    // this test exists to catch a future accidental hardcode in the
    // encoder specifically.
}

TEST_CASE("FreeDV 1600 loopback: encoder->decoder acquires sync with good SNR", "[freedv][modem]") {
    FreeDvEncoder encoder;
    FreeDvDecoder decoder;

    auto speech = MakeSpeechLike(48000, 3.0);
    // 1024-sample blocks, matching the real RX chunk size this project's
    // RX callback delivers (see the FreeDV plan's own RxBufferSize remarks) -
    // encoder chunking doesn't have to match TX's real 64-sample chunk
    // size for THIS test; that's covered separately below.
    auto modem = EncodeInBlocks(encoder, speech, 1024);
    REQUIRE(modem.size() > 0);

    std::vector<float> decoded;
    DecodeInBlocks(decoder, modem, 1024, &decoded);

    auto status = decoder.Status();
    REQUIRE(status.synced);
    // Clean digital loopback (no channel impairment at all) - expect a
    // strongly positive SNR reading, not just "synced".
    REQUIRE(status.snrDb > 10.0f);

    // Decoded length should be in the same ballpark as the input (allowing
    // for codec/modem pipeline latency and resampler edge effects) - not
    // wildly short (would mean most frames were dropped) or wildly long.
    REQUIRE(decoded.size() > speech.size() / 2);
    REQUIRE(decoded.size() < speech.size() * 2);
}

TEST_CASE("FreeDV 1600 decode is independent of the caller's chunking (1024 vs 64 samples)", "[freedv][modem]") {
    // This is the test that actually proves the codec2_fifo + freedv_nin()
    // handling in FreeDvDecoder::Process is correct, not just "happens to
    // work" for one convenient block size - see freedv_modem.hpp's own
    // remarks and the FreeDV plan's own "single most valuable test" note.
    FreeDvEncoder encoder;
    auto speech = MakeSpeechLike(48000, 2.0);
    auto modem = EncodeInBlocks(encoder, speech, 64); // real TX chunk size

    FreeDvDecoder decoderA;
    FreeDvDecoder decoderB;
    size_t lenA = DecodeInBlocks(decoderA, modem, 1024); // real RX chunk size
    size_t lenB = DecodeInBlocks(decoderB, modem, 64);   // real TX chunk size, decoded anyway for this comparison

    REQUIRE(decoderA.Status().synced);
    REQUIRE(decoderB.Status().synced);
    // Allow a small tolerance (a handful of samples) for resampler
    // rounding at the very end of the stream - the decoded length must
    // NOT differ by whole frames' worth of samples between chunkings.
    REQUIRE(std::abs(static_cast<long long>(lenA) - static_cast<long long>(lenB)) < 200);
}

TEST_CASE("FreeDV 1600 stays silent while there is no FreeDV signal", "[freedv][modem]") {
    // A plain tone is not a FreeDV signal: the squelch must hold, rather than
    // pass the receive audio through to the speaker.
    FreeDvDecoder decoder;
    std::vector<float> tone(48000 * 3);
    for (size_t i = 0; i < tone.size(); ++i) {
        tone[i] = static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * 300.0 * static_cast<double>(i) / 48000.0));
    }
    std::vector<float> decoded;
    DecodeInBlocks(decoder, tone, 1024, &decoded);

    REQUIRE_FALSE(decoder.Status().synced);
    // Squelched means no audio at all, or silence.
    for (float s : decoded) REQUIRE(std::abs(s) < 1.0e-4f);
}

TEST_CASE("FreeDvDecoder::Reset clears sync status", "[freedv][modem]") {
    FreeDvEncoder encoder;
    FreeDvDecoder decoder;
    auto speech = MakeSpeechLike(48000, 2.0);
    auto modem = EncodeInBlocks(encoder, speech, 1024);
    DecodeInBlocks(decoder, modem, 1024);
    REQUIRE(decoder.Status().synced);

    decoder.Reset();
    auto status = decoder.Status();
    REQUIRE_FALSE(status.synced);
    REQUIRE(status.snrDb == 0.0f);
}

TEST_CASE("FreeDvEncoder::SetOutputGain scales the emitted modem amplitude", "[freedv][modem]") {
    auto speech = MakeSpeechLike(48000, 1.0);

    FreeDvEncoder unity;
    auto modemUnity = EncodeInBlocks(unity, speech, 1024);

    FreeDvEncoder loud;
    loud.SetOutputGain(2.0f);
    auto modemLoud = EncodeInBlocks(loud, speech, 1024);

    REQUIRE(modemUnity.size() > 0);
    REQUIRE(modemLoud.size() > 0);

    double sumUnity = 0.0, sumLoud = 0.0;
    size_t n = std::min(modemUnity.size(), modemLoud.size());
    for (size_t i = 0; i < n; ++i) {
        sumUnity += std::abs(modemUnity[i]);
        sumLoud += std::abs(modemLoud[i]);
    }
    REQUIRE(sumUnity > 0.0);
    // Not an exact 2x check (resampler ripple differs slightly between
    // runs with different peak levels) - just confirms the gain is
    // actually reaching the output, materially louder.
    REQUIRE(sumLoud > sumUnity * 1.5);
}
