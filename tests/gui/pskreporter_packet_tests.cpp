#include <catch2/catch_test_macros.hpp>

#include "pskreporter_packet.hpp"

using namespace hl2::gui;

// Round-trip tests only - there is no live server in this test
// environment, and sending real UDP traffic to report.pskreporter.info
// during development would risk polluting a real, shared public
// database with test data. These confirm the byte layout is internally
// self-consistent (what DecodePskReporterPacketForTest reads back
// matches what was put in) and that the fixed structural pieces (the
// two templates' own byte-exact layout, hand-verified against WSJT-X's
// own real source before any of this was written - see
// pskreporter_packet.hpp's own citation) come out exactly as designed.

TEST_CASE("BuildPskReporterPacket round-trips a single spot", "[gui][pskreporter]") {
    std::vector<PskReporterSenderSpot> spots;
    PskReporterSenderSpot spot;
    spot.call = "K9AN";
    spot.frequencyHz = 14095600.0;
    spot.snrDb = -12;
    spot.mode = "FT8";
    spot.grid = "EN50";
    spot.flowStartUnixSeconds = 1234567890;
    spots.push_back(spot);

    const auto packet = BuildPskReporterPacket("K1JT", "FN20", "TransmissionOneSDR 0.1", spots,
                                                  /*sequenceNumber=*/1, /*sessionId=*/0xDEADBEEF,
                                                  /*nowUnixSeconds=*/1234567890);

    const auto decoded = DecodePskReporterPacketForTest(packet);
    REQUIRE(decoded.valid);
    CHECK(decoded.receiverCall == "K1JT");
    CHECK(decoded.receiverGrid == "FN20");
    CHECK(decoded.decodingSoftware == "TransmissionOneSDR 0.1");
    REQUIRE(decoded.spots.size() == 1);
    CHECK(decoded.spots[0].call == "K9AN");
    CHECK(decoded.spots[0].frequencyHz == 14095600);
    CHECK(decoded.spots[0].snrDb == -12);
    CHECK(decoded.spots[0].mode == "FT8");
    CHECK(decoded.spots[0].grid == "EN50");
    CHECK(decoded.spots[0].flowStartUnixSeconds == 1234567890);
}

TEST_CASE("BuildPskReporterPacket round-trips a negative SNR correctly (signed byte)", "[gui][pskreporter]") {
    // The real protocol's own sNR field is a signed 1-byte integer - a
    // naive unsigned read-back would turn -20 into 236, not -20. This is
    // the regression test for getting that sign handling right.
    std::vector<PskReporterSenderSpot> spots;
    PskReporterSenderSpot spot;
    spot.call = "W1AW";
    spot.frequencyHz = 7038600.0;
    spot.snrDb = -20;
    spot.mode = "FT4";
    spot.grid = "";
    spot.flowStartUnixSeconds = 1000;
    spots.push_back(spot);

    const auto packet = BuildPskReporterPacket("K1JT", "FN20", "TransmissionOneSDR 0.1", spots, 1, 1, 1000);
    const auto decoded = DecodePskReporterPacketForTest(packet);
    REQUIRE(decoded.valid);
    REQUIRE(decoded.spots.size() == 1);
    CHECK(decoded.spots[0].snrDb == -20);
    CHECK(decoded.spots[0].grid.empty()); // an empty grid round-trips as an empty string, not omitted entirely
}

TEST_CASE("BuildPskReporterPacket round-trips multiple batched spots in order", "[gui][pskreporter]") {
    std::vector<PskReporterSenderSpot> spots;
    for (int i = 0; i < 5; ++i) {
        PskReporterSenderSpot spot;
        spot.call = "CALL" + std::to_string(i);
        spot.frequencyHz = 14095600.0 + i;
        spot.snrDb = -10 - i;
        spot.mode = "FT8";
        spot.grid = "EN50";
        spot.flowStartUnixSeconds = 1000 + i;
        spots.push_back(spot);
    }

    const auto packet = BuildPskReporterPacket("K1JT", "FN20", "TransmissionOneSDR 0.1", spots, 1, 1, 1000);
    const auto decoded = DecodePskReporterPacketForTest(packet);
    REQUIRE(decoded.valid);
    REQUIRE(decoded.spots.size() == 5);
    for (int i = 0; i < 5; ++i) {
        CHECK(decoded.spots[static_cast<size_t>(i)].call == "CALL" + std::to_string(i));
        CHECK(decoded.spots[static_cast<size_t>(i)].snrDb == -10 - i);
    }
}

TEST_CASE("BuildPskReporterPacket round-trips zero spots (receiver info only)", "[gui][pskreporter]") {
    const auto packet = BuildPskReporterPacket("K1JT", "FN20", "TransmissionOneSDR 0.1", {}, 1, 1, 1000);
    const auto decoded = DecodePskReporterPacketForTest(packet);
    REQUIRE(decoded.valid);
    CHECK(decoded.spots.empty());
}

TEST_CASE("BuildPskReporterPacket's declared length always matches the real buffer size", "[gui][pskreporter]") {
    // The length field is self-referential (patched in after the whole
    // packet is built) - this is the one check that would catch a
    // genuine off-by-N in the patching logic even if DecodePskReporter-
    // PacketForTest itself shared the same bug (it doesn't trust the
    // declared length blindly - see its own `if (declaredLen !=
    // packet.size())` guard - this test asserts that check actually
    // passes).
    std::vector<PskReporterSenderSpot> spots(3);
    const auto packet = BuildPskReporterPacket("K1JT", "FN20", "TransmissionOneSDR 0.1", spots, 1, 1, 1000);
    const uint16_t declaredLen = static_cast<uint16_t>((packet[2] << 8) | packet[3]);
    CHECK(declaredLen == packet.size());
}
