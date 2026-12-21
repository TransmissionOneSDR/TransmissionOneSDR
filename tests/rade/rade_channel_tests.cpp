#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <vector>

#include "hl2/rade/rade_channel.hpp"

using namespace hl2::rade;

namespace {
// Same synthetic "voice-like" test signal shape as tools/radae_smoke_test's
// own GenerateTestTone (proven to carry enough pitch structure for LPCNet's
// analysis to lock onto) - kept local here since this is a different
// translation unit and the two aren't meant to share code.
std::vector<float> GenerateTestTone(int sampleRate, double seconds) {
    const size_t n = static_cast<size_t>(seconds * sampleRate);
    std::vector<float> out(n);
    const double baseFreq = 140.0;
    for (size_t i = 0; i < n; i++) {
        const double t = static_cast<double>(i) / sampleRate;
        const double f0 = baseFreq * (1.0 + 0.03 * std::sin(2.0 * 3.14159265 * 4.0 * t));
        double s = 0.6 * std::sin(2.0 * 3.14159265 * f0 * t)
                 + 0.25 * std::sin(2.0 * 3.14159265 * 2.0 * f0 * t)
                 + 0.1 * std::sin(2.0 * 3.14159265 * 3.0 * f0 * t);
        const double envelope = std::min(1.0, t / 0.05) * std::exp(-0.2 * t);
        out[i] = static_cast<float>(s * envelope * 0.5);
    }
    return out;
}
} // namespace

TEST_CASE("RadeChannel opens and closes without crashing", "[rade]") {
    RadeChannel channel(48000, RadeProtocol::V1);
    REQUIRE(channel.Protocol() == RadeProtocol::V1);
}

TEST_CASE("RadeChannel V2 opens and closes without crashing", "[rade]") {
    RadeChannel channel(48000, RadeProtocol::V2);
    REQUIRE(channel.Protocol() == RadeProtocol::V2);
}

TEST_CASE("RadeChannel ProcessTx on silence never crashes and never leaves micClip set", "[rade]") {
    RadeChannel channel(48000, RadeProtocol::V1);
    channel.SetMicGainLinear(1.0);
    std::vector<float> silence(480, 0.0f);
    std::vector<float> out;
    for (int i = 0; i < 20; i++) channel.ProcessTx(silence, out);
    REQUIRE_FALSE(channel.TxStatus().micClip);
}

TEST_CASE("RadeChannel TX->RX loopback achieves real sync and produces decoded audio", "[rade]") {
    // Same real-world lesson tools/radae_smoke_test already proved: this
    // needs several real seconds of continuous signal, fed in small
    // blocks (matching a real mic-capture callback's own cadence), not
    // one giant call - OFDM-style acquisition needs genuine multi-symbol
    // runway, and the resampler/FIFO stages have real latency.
    const int sampleRate = 48000;
    const int blockSize = 480; // 10ms at 48kHz

    RadeChannel tx(sampleRate, RadeProtocol::V1);
    tx.SetMicGainLinear(1.0);
    tx.SetMicRNNoiseEnabled(false); // isolate the modem/vocoder path for this test
    tx.SetMicAgcEnabled(false);
    tx.SetMicEqEnabled(false);

    std::vector<float> tone = GenerateTestTone(sampleRate, 3.0);
    std::vector<float> txOut;
    for (size_t pos = 0; pos + blockSize <= tone.size(); pos += blockSize) {
        std::span<const float> block(tone.data() + pos, blockSize);
        tx.ProcessTx(block, txOut);
    }
    REQUIRE(txOut.size() > 0);

    RadeChannel rx(sampleRate, RadeProtocol::V1);
    std::vector<float> rxOut;
    bool sawSync = false;
    for (size_t pos = 0; pos + blockSize <= txOut.size(); pos += blockSize) {
        std::span<const float> block(txOut.data() + pos, blockSize);
        rx.ProcessRx(block, rxOut);
        if (rx.RxStatus().sync) sawSync = true;
    }

    REQUIRE(sawSync);
    REQUIRE(rxOut.size() > 0);
    float peak = 0.0f;
    for (float s : rxOut) peak = std::max(peak, std::abs(s));
    REQUIRE(peak > 1e-4f);
    for (float s : rxOut) REQUIRE(std::isfinite(s));
}

TEST_CASE("RadeChannel EooFlushed starts true and goes false then true again after a request", "[rade]") {
    RadeChannel channel(48000, RadeProtocol::V1);
    REQUIRE(channel.EooFlushed());
    channel.RequestEndOfOver("N0CALL");
    REQUIRE_FALSE(channel.EooFlushed());

    std::vector<float> silence(480, 0.0f);
    std::vector<float> out;
    bool flushed = false;
    for (int i = 0; i < 200 && !flushed; i++) {
        channel.ProcessTx(silence, out);
        flushed = channel.EooFlushed();
    }
    REQUIRE(flushed);
}

TEST_CASE("RadeChannel V2 still receives after a sample that is not a number", "[rade]") {
    // The older RADE builds stopped receiving for good after one such sample (official rade_c fix of November 2026).
    const int sampleRate = 48000;
    const int blockSize = 480;
    RadeChannel tx(sampleRate, RadeProtocol::V2);
    tx.SetMicRNNoiseEnabled(false);
    tx.SetMicAgcEnabled(false);
    tx.SetMicEqEnabled(false);
    const std::vector<float> tone = GenerateTestTone(sampleRate, 4.0);
    std::vector<float> over;
    for (size_t pos = 0; pos + blockSize <= tone.size(); pos += blockSize)
        tx.ProcessTx(std::span<const float>(tone.data() + pos, blockSize), over);
    REQUIRE(over.size() > static_cast<size_t>(sampleRate * 3));

    RadeChannel rx(sampleRate, RadeProtocol::V2);
    std::vector<float> out;
    std::vector<float> bad(blockSize, 0.0f);
    bad[100] = std::numeric_limits<float>::quiet_NaN();
    rx.ProcessRx(bad, out);
    const std::vector<float> quiet(blockSize, 0.0f);
    for (int i = 0; i < 100; ++i) rx.ProcessRx(quiet, out);
    out.clear();
    bool sawSync = false;
    for (size_t pos = 0; pos + blockSize <= over.size(); pos += blockSize) {
        rx.ProcessRx(std::span<const float>(over.data() + pos, blockSize), out);
        if (rx.RxStatus().sync) sawSync = true;
    }
    CHECK(sawSync);
    REQUIRE_FALSE(out.empty());
    bool allFinite = true;
    for (float v : out) allFinite = allFinite && std::isfinite(v);
    CHECK(allFinite);
}
