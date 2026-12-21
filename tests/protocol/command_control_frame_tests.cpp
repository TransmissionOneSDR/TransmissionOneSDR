#include <catch2/catch_test_macros.hpp>

#include "hl2/protocol/command_control_frame.hpp"

using namespace hl2::protocol;

TEST_CASE("CommandControlFrame::Build packs register address and MOX into C0", "[protocol]") {
    auto frame = CommandControlFrame::Build(0x01, 0, /*mox=*/false);
    REQUIRE(frame[0] == (0x01 << 1));

    auto frameMox = CommandControlFrame::Build(0x01, 0, /*mox=*/true);
    REQUIRE(frameMox[0] == ((0x01 << 1) | 1));
}

TEST_CASE("CommandControlFrame::Build packs value big-endian across C1-C4", "[protocol]") {
    auto frame = CommandControlFrame::Build(0x00, 0x12345678);
    REQUIRE(frame[1] == 0x12);
    REQUIRE(frame[2] == 0x34);
    REQUIRE(frame[3] == 0x56);
    REQUIRE(frame[4] == 0x78);
}

TEST_CASE("SetTxFrequency writes register 0x01", "[protocol]") {
    auto frame = CommandControlFrame::SetTxFrequency(14250000);
    REQUIRE(frame[0] == (0x01 << 1));
    uint32_t value = (frame[1] << 24) | (frame[2] << 16) | (frame[3] << 8) | frame[4];
    REQUIRE(value == 14250000u);
}

TEST_CASE("SetReceiverFrequency maps receiver index 1-4 to registers 0x02-0x05", "[protocol]") {
    for (int rx = 1; rx <= 4; rx++) {
        auto frame = CommandControlFrame::SetReceiverFrequency(rx, 7100000);
        REQUIRE(frame[0] == ((0x02 + (rx - 1)) << 1));
    }
}

TEST_CASE("SetReceiverFrequency rejects out-of-range receiver index", "[protocol]") {
    REQUIRE_THROWS_AS(CommandControlFrame::SetReceiverFrequency(0, 7100000), std::out_of_range);
    REQUIRE_THROWS_AS(CommandControlFrame::SetReceiverFrequency(5, 7100000), std::out_of_range);
}

TEST_CASE("SetReceiverFrequency(1, ...) is identical to SetRx1Frequency", "[protocol]") {
    auto a = CommandControlFrame::SetReceiverFrequency(1, 14074000);
    auto b = CommandControlFrame::SetRx1Frequency(14074000);
    REQUIRE(a == b);
}

TEST_CASE("SetGeneralConfig encodes receiver count as count-1 in bits [6:3]", "[protocol]") {
    auto frame = CommandControlFrame::SetGeneralConfig(4, HermesSampleRate::Rate48kHz);
    uint32_t value = (frame[1] << 24) | (frame[2] << 16) | (frame[3] << 8) | frame[4];
    REQUIRE(((value >> 3) & 0x0F) == 3); // count-1 = 3 for a count of 4
}

TEST_CASE("SetGeneralConfig encodes sample rate in bits [25:24]", "[protocol]") {
    auto frame = CommandControlFrame::SetGeneralConfig(1, HermesSampleRate::Rate192kHz);
    uint32_t value = (frame[1] << 24) | (frame[2] << 16) | (frame[3] << 8) | frame[4];
    REQUIRE(((value >> 24) & 0x03) == 0b10);
}

TEST_CASE("SetGeneralConfig rejects out-of-range receiver count", "[protocol]") {
    REQUIRE_THROWS_AS(CommandControlFrame::SetGeneralConfig(0, HermesSampleRate::Rate48kHz), std::out_of_range);
    REQUIRE_THROWS_AS(CommandControlFrame::SetGeneralConfig(13, HermesSampleRate::Rate48kHz), std::out_of_range);
}

TEST_CASE("SetRxAttenuation inverts against the register's gain sense and always sets bit 6", "[protocol]") {
    // attenuation=0 (max gain, +19dB) -> register value 31 | bit6
    auto maxGain = CommandControlFrame::SetRxAttenuation(0);
    uint32_t maxGainValue = (maxGain[1] << 24) | (maxGain[2] << 16) | (maxGain[3] << 8) | maxGain[4];
    REQUIRE(maxGainValue == (31u | (1u << 6)));

    // attenuation=31 (min gain, -12dB) -> register value 0 | bit6
    auto minGain = CommandControlFrame::SetRxAttenuation(31);
    uint32_t minGainValue = (minGain[1] << 24) | (minGain[2] << 16) | (minGain[3] << 8) | minGain[4];
    REQUIRE(minGainValue == (0u | (1u << 6)));
}

TEST_CASE("SetRxAttenuation rejects out-of-range values", "[protocol]") {
    REQUIRE_THROWS_AS(CommandControlFrame::SetRxAttenuation(-1), std::out_of_range);
    REQUIRE_THROWS_AS(CommandControlFrame::SetRxAttenuation(32), std::out_of_range);
}

TEST_CASE("SetAntennaAndPaState never sets both bit18 and bit19", "[protocol]") {
    auto rxOnly = CommandControlFrame::SetAntennaAndPaState(/*paEnabled=*/false);
    uint32_t rxValue = (rxOnly[1] << 24) | (rxOnly[2] << 16) | (rxOnly[3] << 8) | rxOnly[4];
    REQUIRE((rxValue & (1u << 18)) != 0);
    REQUIRE((rxValue & (1u << 19)) == 0);

    auto txOn = CommandControlFrame::SetAntennaAndPaState(/*paEnabled=*/true);
    uint32_t txValue = (txOn[1] << 24) | (txOn[2] << 16) | (txOn[3] << 8) | txOn[4];
    REQUIRE((txValue & (1u << 18)) == 0);
    REQUIRE((txValue & (1u << 19)) != 0);
}

TEST_CASE("SetTxLatencyAndPttHang packs latency into C4 and hang into C3", "[protocol]") {
    auto frame = CommandControlFrame::SetTxLatencyAndPttHang(20, 12);
    REQUIRE(frame[3] == 12);
    REQUIRE(frame[4] == 20);
}

TEST_CASE("Standard Protocol 1 adaptation keeps only the receive-only registers", "[protocol]") {
    // Receiver frequencies pass through, with the MOX bit forced off.
    const auto rx2 = CommandControlFrame::AdaptForStandardProtocol1(CommandControlFrame::SetReceiverFrequency(2, 7'074'000, /*mox=*/true));
    REQUIRE(rx2.has_value());
    CHECK((*rx2)[0] == (0x03 << 1));
    CHECK(*rx2 == CommandControlFrame::SetReceiverFrequency(2, 7'074'000));

    // General config: sample rate, open collector and receiver count survive; the HL2-only bits do not.
    const auto general = CommandControlFrame::AdaptForStandardProtocol1(
        CommandControlFrame::SetGeneralConfig(2, HermesSampleRate::Rate192kHz, /*rxAntennaBit=*/true, 0x05, /*bandVolts=*/true, /*disablePsSync=*/true, /*duplex=*/true));
    REQUIRE(general.has_value());
    CHECK((*general)[1] == 0x02);        // 192 kHz
    CHECK((*general)[2] == (0x05 << 1)); // open collector
    CHECK((*general)[3] == 0x00);        // no band volts / ps sync / rx antenna bits (ADC dither, random, Alex)
    CHECK((*general)[4] == (1 << 3));    // two receivers, no duplex

    // Everything transmit-related or Hermes-Lite-specific is dropped.
    CHECK_FALSE(CommandControlFrame::AdaptForStandardProtocol1(CommandControlFrame::SetTxFrequency(7'074'000)).has_value());
    CHECK_FALSE(CommandControlFrame::AdaptForStandardProtocol1(CommandControlFrame::SetAntennaAndPaState(true, 15)).has_value());
    CHECK_FALSE(CommandControlFrame::AdaptForStandardProtocol1(CommandControlFrame::SetRxGainFullRange(40)).has_value());
    CHECK_FALSE(CommandControlFrame::AdaptForStandardProtocol1(CommandControlFrame::SetTxLatencyAndPttHang(20, 12)).has_value());
    CHECK_FALSE(CommandControlFrame::AdaptForStandardProtocol1(CommandControlFrame::SetCwEnable(true, 50, 10)).has_value());
    CHECK_FALSE(CommandControlFrame::AdaptForStandardProtocol1(CommandControlFrame::SetI2C(1, false, true, 0x20, 0, 0)).has_value());
    CHECK_FALSE(CommandControlFrame::AdaptForStandardProtocol1(CommandControlFrame::SetResetOnDisconnect(true)).has_value());
}

TEST_CASE("Standard Protocol 1 step attenuator sets dB and the enable bit", "[protocol]") {
    const auto f = CommandControlFrame::SetStandardStepAttenuator(12);
    CHECK(f[0] == (0x0A << 1));
    CHECK(f[4] == (12 | 0x20));
    CHECK_THROWS(CommandControlFrame::SetStandardStepAttenuator(32));
}

TEST_CASE("PureSignal enable is register 0x0a bit 22 and leaves the LNA bits alone", "[protocol][puresignal]") {
    using hl2::protocol::CommandControlFrame;
    const auto lna = CommandControlFrame::SetRxAttenuation(10);   // 0x0a, bit 6 + LNA field
    const auto on = CommandControlFrame::WithPureSignal(lna, true);
    CHECK(on[0] == lna[0]);                       // same register (0x0a), mox bit untouched
    uint32_t value = (uint32_t(on[1]) << 24) | (uint32_t(on[2]) << 16) | (uint32_t(on[3]) << 8) | on[4];
    CHECK((value & (1u << 22)) != 0);
    CHECK((value & 0x7F) == ((31u - 10u) | 0x40u));   // LNA bits [6] and [5:0] unchanged
    const auto off = CommandControlFrame::WithPureSignal(on, false);
    CHECK(off == lna);                             // clearing gives back exactly the original frame
    CHECK(CommandControlFrame::WithPureSignal(off, false) == lna);
    CHECK(CommandControlFrame::WithPureSignal(on, true) == on);
}

TEST_CASE("TX LNA gain is register 0x0e: enable bit 15 and gain in bits 13:8 only", "[protocol][puresignal]") {
    using hl2::protocol::CommandControlFrame;
    const auto f = CommandControlFrame::SetTxLnaGain(true, 31);
    CHECK(f[0] == (0x0e << 1));
    const uint32_t v = (uint32_t(f[1]) << 24) | (uint32_t(f[2]) << 16) | (uint32_t(f[3]) << 8) | f[4];
    CHECK(v == ((1u << 15) | (31u << 8)));
    const auto off = CommandControlFrame::SetTxLnaGain(false, 60);
    const uint32_t w = (uint32_t(off[1]) << 24) | (uint32_t(off[2]) << 16) | (uint32_t(off[3]) << 8) | off[4];
    CHECK(w == (60u << 8));
    CHECK_THROWS(CommandControlFrame::SetTxLnaGain(true, 61));
    CHECK_THROWS(CommandControlFrame::SetTxLnaGain(true, -1));
}

TEST_CASE("Keyed PureSignal gain rides in register 0x0a C4 and keeps the PureSignal bit", "[protocol][puresignal]") {
    using hl2::protocol::CommandControlFrame;
    const auto rx = CommandControlFrame::WithPureSignal(CommandControlFrame::SetRxGainFullRange(20), true);
    const auto tx = CommandControlFrame::WithTxGain(rx, 59);
    CHECK(tx[0] == rx[0]);
    CHECK(tx[1] == rx[1]);
    CHECK(tx[2] == rx[2]);                  // PureSignal bit 22 untouched
    CHECK(tx[3] == rx[3]);
    CHECK(tx[4] == (0x40 | 59));            // full-range enable + gain
    CHECK(CommandControlFrame::WithTxGain(rx, 99)[4] == (0x40 | 60));   // clamped
    CHECK(CommandControlFrame::WithTxGain(rx, -5)[4] == 0x40);
}
