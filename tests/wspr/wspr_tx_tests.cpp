#include <cmath>
#include <catch2/catch_test_macros.hpp>

#include "hl2/wspr/wspr_fec.hpp"
#include "hl2/wspr/wspr_modulator.hpp"
#include "hl2/wspr/wspr_symbols.hpp"
#include "hl2/wspr/wspr_tx.hpp"

using namespace hl2::wspr;

TEST_CASE("SynthesizeWsprAudio runs the full chain and produces the right amount of audio", "[wspr]") {
    WsprMessage msg;
    msg.callsign = "K1JT";
    msg.locator = "FN20";
    msg.powerDbm = 37;
    const auto audio = SynthesizeWsprAudio(msg, 1500.0f, 12000.0f);
    REQUIRE(audio.has_value());
    CHECK(audio->size() == static_cast<size_t>(std::lround(162 * kWsprSymbolPeriodSeconds * 12000.0)));
}

TEST_CASE("SynthesizeWsprAudio returns nullopt for a message PackWsprMessage would reject", "[wspr]") {
    WsprMessage msg;
    msg.callsign = "K1JT";
    msg.locator = "NOTAGRID";
    msg.powerDbm = 37;
    CHECK(!SynthesizeWsprAudio(msg, 1500.0f, 12000.0f).has_value());
}

TEST_CASE("CombineWithSync produces only values 0-3 and differs between two different messages", "[wspr]") {
    // Not a decode (see wspr_rx_tests.cpp for the RX-side round trip),
    // but confirms the full encode pipeline (pack -> expand ->
    // convolutional encode -> interleave -> combine with sync) runs
    // end-to-end and produces genuinely different symbol streams for
    // different messages, not some degenerate constant output.
    auto symbolsFor = [](const char* call) {
        WsprMessage msg;
        msg.callsign = call;
        msg.locator = "FN20";
        msg.powerDbm = 37;
        const auto packed = PackWsprMessage(msg);
        REQUIRE(packed.has_value());
        return CombineWithSync(BitReverseInterleave(ConvolutionalEncode(ExpandTo81Bits(*packed))));
    };
    const auto a = symbolsFor("K1JT");
    const auto b = symbolsFor("W1AW");
    for (uint8_t s : a) CHECK(s <= 3);
    for (uint8_t s : b) CHECK(s <= 3);
    CHECK(a != b);
}
