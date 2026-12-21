#include <catch2/catch_test_macros.hpp>

#include "hl2/protocol/metis_frames.hpp"

using namespace hl2::protocol;

TEST_CASE("MetisStartStopFrame::Build has the right length and header", "[protocol]") {
    auto frame = MetisStartStopFrame::Build(MetisStartStopFrame::Streams::Iq);
    REQUIRE(frame.size() == MetisStartStopFrame::FrameLength);
    REQUIRE(frame[0] == 0xEF);
    REQUIRE(frame[1] == 0xFE);
    REQUIRE(frame[2] == 0x04);
    REQUIRE(frame[3] == static_cast<uint8_t>(MetisStartStopFrame::Streams::Iq));
}

TEST_CASE("MetisStartStopFrame::Streams can be combined with operator|", "[protocol]") {
    auto both = MetisStartStopFrame::Streams::Iq | MetisStartStopFrame::Streams::Wideband;
    REQUIRE(static_cast<uint8_t>(both) == 0b11);
}

TEST_CASE("MetisEndpointFrame::Build has the right length and header", "[protocol]") {
    auto cc = CommandControlFrame::SetTxFrequency(14250000);
    auto frame = MetisEndpointFrame::Build(cc);
    REQUIRE(frame.size() == MetisEndpointFrame::FrameLength);
    REQUIRE(frame[0] == 0xEF);
    REQUIRE(frame[1] == 0xFE);
    REQUIRE(frame[2] == 0x01);
    REQUIRE(frame[3] == 0x02);
}

TEST_CASE("MetisEndpointFrame::Build places sync bytes and C&C at both chunk starts", "[protocol]") {
    auto cc = CommandControlFrame::SetTxFrequency(14250000);
    auto frame = MetisEndpointFrame::Build(cc);

    // Chunk 1 starts at byte 8.
    REQUIRE(frame[8] == 0x7F);
    REQUIRE(frame[9] == 0x7F);
    REQUIRE(frame[10] == 0x7F);
    for (int i = 0; i < 5; i++) REQUIRE(frame[11 + i] == cc[static_cast<size_t>(i)]);

    // Chunk 2 starts at byte 8 + 512 = 520.
    REQUIRE(frame[520] == 0x7F);
    REQUIRE(frame[521] == 0x7F);
    REQUIRE(frame[522] == 0x7F);
    for (int i = 0; i < 5; i++) REQUIRE(frame[523 + i] == cc[static_cast<size_t>(i)]);
}

TEST_CASE("MetisEndpointFrame::Build increments the sequence number across calls", "[protocol]") {
    auto cc = CommandControlFrame::SetTxFrequency(14250000);
    auto frame1 = MetisEndpointFrame::Build(cc);
    auto frame2 = MetisEndpointFrame::Build(cc);

    uint32_t seq1 = (static_cast<uint32_t>(frame1[4]) << 24) | (static_cast<uint32_t>(frame1[5]) << 16)
        | (static_cast<uint32_t>(frame1[6]) << 8) | frame1[7];
    uint32_t seq2 = (static_cast<uint32_t>(frame2[4]) << 24) | (static_cast<uint32_t>(frame2[5]) << 16)
        | (static_cast<uint32_t>(frame2[6]) << 8) | frame2[7];

    REQUIRE(seq2 == seq1 + 1);
}

TEST_CASE("MetisEndpointFrame::Build splits TX samples across both chunks without overlap", "[protocol]") {
    auto cc = CommandControlFrame::SetTxFrequency(14250000);
    // SampleAreaLength = 512 - 3 - 5 = 504. Fill 600 bytes (spans both chunks).
    std::vector<uint8_t> samples(600);
    for (size_t i = 0; i < samples.size(); i++) samples[i] = static_cast<uint8_t>(i);

    auto frame = MetisEndpointFrame::Build(cc, samples);

    // First chunk's sample area starts at 8 + 3 + 5 = 16, holds 504 bytes.
    REQUIRE(frame[16] == samples[0]);
    REQUIRE(frame[16 + 503] == samples[503]);

    // Second chunk's sample area starts at 8 + 512 + 3 + 5 = 528, holds the
    // remaining 96 bytes (600 - 504), with NO overlap/duplication - a real
    // bug found and fixed previously (the split point used to be off by 3 bytes).
    REQUIRE(frame[528] == samples[504]);
    REQUIRE(frame[528 + 95] == samples[599]);
}
