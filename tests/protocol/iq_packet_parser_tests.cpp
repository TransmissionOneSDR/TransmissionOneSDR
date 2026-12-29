#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "hl2/protocol/iq_packet_parser.hpp"

using namespace hl2::protocol;
using Catch::Approx;

namespace {

constexpr int FrameLength = IqPacketParser::FrameLength;
constexpr int HeaderLength = 8;
constexpr int ChunkLength = 512;
constexpr int SampleAreaStart = 3 + 5; // sync bytes + C&C-echo field

std::vector<uint8_t> MakeValidFrameShell() {
    std::vector<uint8_t> frame(FrameLength, 0);
    frame[0] = 0xEF;
    frame[1] = 0xFE;
    frame[2] = 0x01;
    // Sync bytes for each chunk.
    for (int chunk = 0; chunk < 2; chunk++) {
        int base = HeaderLength + chunk * ChunkLength;
        frame[static_cast<size_t>(base)] = 0x7F;
        frame[static_cast<size_t>(base) + 1] = 0x7F;
        frame[static_cast<size_t>(base) + 2] = 0x7F;
    }
    return frame;
}

void WriteSample(std::vector<uint8_t>& frame, int chunk, int sampleIndex, int32_t iRaw, int32_t qRaw) {
    int base = HeaderLength + chunk * ChunkLength + SampleAreaStart + sampleIndex * 8;
    frame[static_cast<size_t>(base)] = static_cast<uint8_t>((iRaw >> 16) & 0xFF);
    frame[static_cast<size_t>(base) + 1] = static_cast<uint8_t>((iRaw >> 8) & 0xFF);
    frame[static_cast<size_t>(base) + 2] = static_cast<uint8_t>(iRaw & 0xFF);
    frame[static_cast<size_t>(base) + 3] = static_cast<uint8_t>((qRaw >> 16) & 0xFF);
    frame[static_cast<size_t>(base) + 4] = static_cast<uint8_t>((qRaw >> 8) & 0xFF);
    frame[static_cast<size_t>(base) + 5] = static_cast<uint8_t>(qRaw & 0xFF);
}

// RX2 - a real second receiver, 2026-08-13 (the project plan) -
// writes one sample into a multi-receiver frame's own real interleaved
// layout: each "group" is receiverCount*6 + 2 bytes (6 bytes/receiver - 3
// I + 3 Q, cycled through receivers 0..N-1 - plus one shared 2-byte mic
// sample per group), confirmed directly against
// IqPacketParser::DecodeChunkMultiReceiver's own real implementation
// ((512-8)/((receivers*6)+2) sample groups per chunk). groupIndex is
// 0-based within the chunk's own sample area; receiverIndex is 0-based
// (0 = RX1).
void WriteMultiReceiverSample(
    std::vector<uint8_t>& frame, int chunk, int receiverCount, int groupIndex, int receiverIndex,
    int32_t iRaw, int32_t qRaw) {
    int bytesPerGroup = receiverCount * 6 + 2;
    int base = HeaderLength + chunk * ChunkLength + SampleAreaStart + groupIndex * bytesPerGroup + receiverIndex * 6;
    frame[static_cast<size_t>(base)] = static_cast<uint8_t>((iRaw >> 16) & 0xFF);
    frame[static_cast<size_t>(base) + 1] = static_cast<uint8_t>((iRaw >> 8) & 0xFF);
    frame[static_cast<size_t>(base) + 2] = static_cast<uint8_t>(iRaw & 0xFF);
    frame[static_cast<size_t>(base) + 3] = static_cast<uint8_t>((qRaw >> 16) & 0xFF);
    frame[static_cast<size_t>(base) + 4] = static_cast<uint8_t>((qRaw >> 8) & 0xFF);
    frame[static_cast<size_t>(base) + 5] = static_cast<uint8_t>(qRaw & 0xFF);
}

} // namespace

TEST_CASE("LooksLikeValidFrame requires the exact 1032-byte length and 0xEF 0xFE 0x01 header", "[protocol]") {
    REQUIRE(IqPacketParser::LooksLikeValidFrame(MakeValidFrameShell()));

    auto tooShort = std::vector<uint8_t>(100, 0);
    REQUIRE_FALSE(IqPacketParser::LooksLikeValidFrame(tooShort));

    auto wrongHeader = MakeValidFrameShell();
    wrongHeader[2] = 0x02; // discovery header, not data
    REQUIRE_FALSE(IqPacketParser::LooksLikeValidFrame(wrongHeader));
}

TEST_CASE("Decode returns empty for an invalid frame rather than throwing", "[protocol]") {
    auto invalid = std::vector<uint8_t>(10, 0);
    auto samples = IqPacketParser::Decode(invalid);
    REQUIRE(samples.empty());
}

TEST_CASE("Decode round-trips known 24-bit signed I/Q values to normalized floats", "[protocol]") {
    auto frame = MakeValidFrameShell();
    // Full-scale positive (2^23 - 1) -> +1.0, full-scale negative (-2^23) -> -1.0-ish.
    WriteSample(frame, 0, 0, 8388607, -8388608);

    auto samples = IqPacketParser::Decode(frame);
    REQUIRE_FALSE(samples.empty());
    REQUIRE(samples[0].I == Approx(1.0f).margin(0.0001));
    REQUIRE(samples[0].Q == Approx(-1.0f).margin(0.0001));
}

TEST_CASE("Decode reads both 512-byte chunks", "[protocol]") {
    auto frame = MakeValidFrameShell();
    WriteSample(frame, 0, 0, 1000, 2000);
    WriteSample(frame, 1, 0, 3000, 4000);

    auto samples = IqPacketParser::Decode(frame);
    // 63 samples per chunk (504 sample-area bytes / 8), so chunk 1's first
    // sample lands at index 63.
    REQUIRE(samples.size() == 126);
    REQUIRE(samples[0].I == Approx(1000.0 / 8388607.0).margin(0.0000001));
    REQUIRE(samples[63].I == Approx(3000.0 / 8388607.0).margin(0.0000001));
}

TEST_CASE("TryDecodeForwardPowerRaw finds RADDR=0x01 with ACK clear", "[protocol]") {
    auto frame = MakeValidFrameShell();
    int base = HeaderLength; // chunk 0
    frame[static_cast<size_t>(base) + 3] = 0x01 << 3; // ACK=0, RADDR=1
    frame[static_cast<size_t>(base) + 6] = 0x12; // C3
    frame[static_cast<size_t>(base) + 7] = 0x34; // C4

    auto power = IqPacketParser::TryDecodeForwardPowerRaw(frame);
    REQUIRE(power.has_value());
    REQUIRE(*power == 0x1234);
}

TEST_CASE("TryDecodeForwardPowerRaw returns nullopt when neither chunk carries RADDR=0x01", "[protocol]") {
    auto frame = MakeValidFrameShell(); // C0 defaults to 0 in both chunks -> RADDR=0, not 1
    auto power = IqPacketParser::TryDecodeForwardPowerRaw(frame);
    REQUIRE_FALSE(power.has_value());
}

TEST_CASE("TryDecodeReflectedPowerRaw finds RADDR=0x02 with ACK clear", "[protocol]") {
    auto frame = MakeValidFrameShell();
    int base = HeaderLength; // chunk 0
    frame[static_cast<size_t>(base) + 3] = 0x02 << 3; // ACK=0, RADDR=2
    // Real reflected power (AIN2, rev_power) lives in C1,C2 - see the
    // reference implementation's own source (networkproto1.c case 0x10) confirmed 2026-09-01.
    // C3,C4 is a DIFFERENT reading (AIN3, user_adc0/"PA Volts") on this
    // same register - set to a different value here specifically to catch
    // a regression back to the original (wrong) C3,C4 read.
    frame[static_cast<size_t>(base) + 4] = 0x56; // C1
    frame[static_cast<size_t>(base) + 5] = 0x78; // C2
    frame[static_cast<size_t>(base) + 6] = 0x11; // C3 - NOT the reflected-power field, must not leak in
    frame[static_cast<size_t>(base) + 7] = 0x22; // C4 - NOT the reflected-power field, must not leak in

    auto power = IqPacketParser::TryDecodeReflectedPowerRaw(frame);
    REQUIRE(power.has_value());
    REQUIRE(*power == 0x5678);
}

TEST_CASE("TryDecodeReflectedPowerRaw returns nullopt when neither chunk carries RADDR=0x02", "[protocol]") {
    auto frame = MakeValidFrameShell(); // C0 defaults to 0 in both chunks -> RADDR=0, not 2
    auto power = IqPacketParser::TryDecodeReflectedPowerRaw(frame);
    REQUIRE_FALSE(power.has_value());
}

TEST_CASE("TryDecodeReflectedPowerRaw does not confuse RADDR=0x01 (forward) with RADDR=0x02 (reflected)", "[protocol]") {
    auto frame = MakeValidFrameShell();
    int base = HeaderLength;
    frame[static_cast<size_t>(base) + 3] = 0x01 << 3; // ACK=0, RADDR=1 (forward, not reflected)
    frame[static_cast<size_t>(base) + 6] = 0x12;
    frame[static_cast<size_t>(base) + 7] = 0x34;

    auto reflected = IqPacketParser::TryDecodeReflectedPowerRaw(frame);
    REQUIRE_FALSE(reflected.has_value());
    // Sanity: the same frame DOES decode as forward power.
    auto forward = IqPacketParser::TryDecodeForwardPowerRaw(frame);
    REQUIRE(forward.has_value());
    REQUIRE(*forward == 0x1234);
}

TEST_CASE("TryDecodeAdcOverload finds RADDR=0x00 bit 0 with ACK clear", "[protocol]") {
    auto frame = MakeValidFrameShell();
    int base = HeaderLength;
    frame[static_cast<size_t>(base) + 3] = 0x00 << 3; // ACK=0, RADDR=0
    frame[static_cast<size_t>(base) + 4] = 0x01; // C1 bit 0 set
    // "Second chunk wins" per TryDecodeAdcOverload's own real semantics -
    // give chunk 2 an ACK=1 so it's ignored, rather than the shell's
    // default all-zero C0, which would ALSO parse as a (false) RADDR=0
    // reading and legitimately overwrite chunk 1's true value.
    int secondChunkBase = HeaderLength + ChunkLength;
    frame[static_cast<size_t>(secondChunkBase) + 3] = 0x80;

    auto overload = IqPacketParser::TryDecodeAdcOverload(frame);
    REQUIRE(overload.has_value());
    REQUIRE(*overload == true);
}

TEST_CASE("TryDecodeHardwarePtt reads C0 bit 0 unconditionally, no ACK/RADDR gating", "[protocol]") {
    auto frame = MakeValidFrameShell();
    int secondChunkBase = HeaderLength + ChunkLength;
    // Even with ACK set (0x80), PTT should still be read - the reference
    // implementation has no ACK gate here.
    frame[static_cast<size_t>(secondChunkBase) + 3] = 0x80 | 0x01;

    auto ptt = IqPacketParser::TryDecodeHardwarePtt(frame);
    REQUIRE(ptt.has_value());
    REQUIRE(*ptt == true);
}

TEST_CASE("TryDecodeI2CResponse requires the ACK bit set", "[protocol]") {
    auto frame = MakeValidFrameShell();
    int base = HeaderLength;
    frame[static_cast<size_t>(base) + 3] = 0x80; // ACK=1
    frame[static_cast<size_t>(base) + 4] = 0xAA;
    frame[static_cast<size_t>(base) + 5] = 0xBB;
    frame[static_cast<size_t>(base) + 6] = 0xCC;
    frame[static_cast<size_t>(base) + 7] = 0xDD;

    auto response = IqPacketParser::TryDecodeI2CResponse(frame);
    REQUIRE(response.has_value());
    REQUIRE((*response)[0] == 0xAA);
    REQUIRE((*response)[3] == 0xDD);
}

TEST_CASE("DecodeMultiReceiver with receiverCount=1 matches Decode exactly", "[protocol]") {
    auto frame = MakeValidFrameShell();
    WriteSample(frame, 0, 0, 5000, 6000);

    auto single = IqPacketParser::Decode(frame);
    auto multi = IqPacketParser::DecodeMultiReceiver(frame, 1);

    REQUIRE(multi.size() == 1);
    REQUIRE(multi[0].size() == single.size());
    REQUIRE(multi[0][0].I == single[0].I);
    REQUIRE(multi[0][0].Q == single[0].Q);
}

TEST_CASE("DecodeMultiReceiver rejects out-of-range receiver counts", "[protocol]") {
    auto frame = MakeValidFrameShell();
    REQUIRE_THROWS_AS(IqPacketParser::DecodeMultiReceiver(frame, 0), std::out_of_range);
    REQUIRE_THROWS_AS(IqPacketParser::DecodeMultiReceiver(frame, 5), std::out_of_range);
}

TEST_CASE("DecodeMultiReceiver interleaves N=2 receivers against a known-correct byte layout", "[protocol]") {
    // RX2 - a real second receiver, 2026-08-13 (the project plan) - the real N>=2 interleaving math (DecodeChunkMultiReceiver)
    // had no test against a known-correct multi-receiver byte layout before
    // this (only receiverCount=1, which trivially degenerates to the same
    // math as plain Decode, and out-of-range rejection, were covered).
    auto frame = MakeValidFrameShell();
    // Two full 2-receiver groups in chunk 0: group 0 is RX1=(1000,2000)/
    // RX2=(3000,4000), group 1 is RX1=(5000,6000)/RX2=(7000,8000) - proves
    // both WHICH receiver a sample lands in (interleaving) and WHICH group
    // (ordering) are both read correctly, not just "some 2-receiver value."
    WriteMultiReceiverSample(frame, /*chunk=*/0, /*receiverCount=*/2, /*groupIndex=*/0, /*receiverIndex=*/0, 1000, 2000);
    WriteMultiReceiverSample(frame, /*chunk=*/0, /*receiverCount=*/2, /*groupIndex=*/0, /*receiverIndex=*/1, 3000, 4000);
    WriteMultiReceiverSample(frame, /*chunk=*/0, /*receiverCount=*/2, /*groupIndex=*/1, /*receiverIndex=*/0, 5000, 6000);
    WriteMultiReceiverSample(frame, /*chunk=*/0, /*receiverCount=*/2, /*groupIndex=*/1, /*receiverIndex=*/1, 7000, 8000);

    auto perReceiver = IqPacketParser::DecodeMultiReceiver(frame, 2);

    REQUIRE(perReceiver.size() == 2);
    // 504 sample-area bytes / (2*6+2=14 bytes/group) = 36 groups/chunk,
    // both chunks identical shell (all-zero beyond what was explicitly
    // written above) => 72 groups/samples total per receiver.
    REQUIRE(perReceiver[0].size() == 72);
    REQUIRE(perReceiver[1].size() == 72);

    REQUIRE(perReceiver[0][0].I == Approx(1000.0 / 8388607.0).margin(0.0000001));
    REQUIRE(perReceiver[0][0].Q == Approx(2000.0 / 8388607.0).margin(0.0000001));
    REQUIRE(perReceiver[1][0].I == Approx(3000.0 / 8388607.0).margin(0.0000001));
    REQUIRE(perReceiver[1][0].Q == Approx(4000.0 / 8388607.0).margin(0.0000001));
    REQUIRE(perReceiver[0][1].I == Approx(5000.0 / 8388607.0).margin(0.0000001));
    REQUIRE(perReceiver[0][1].Q == Approx(6000.0 / 8388607.0).margin(0.0000001));
    REQUIRE(perReceiver[1][1].I == Approx(7000.0 / 8388607.0).margin(0.0000001));
    REQUIRE(perReceiver[1][1].Q == Approx(8000.0 / 8388607.0).margin(0.0000001));
}
