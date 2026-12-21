#include <catch2/catch_test_macros.hpp>

#include "hl2/hardware/rotator_line_parser.hpp"

using namespace hl2::hardware;

TEST_CASE("RotatorLineParser is unknown until the first real reply", "[hardware][rotator]") {
    RotatorLineParser parser;
    REQUIRE_FALSE(parser.Current().azimuthKnown);
}

TEST_CASE("RotatorLineParser parses the commonly documented sign-prefixed GS-232B reply", "[hardware][rotator]") {
    RotatorLineParser parser;
    REQUIRE(parser.ParseLine("+0180") == true);
    const auto& s = parser.Current();
    REQUIRE(s.azimuthKnown);
    REQUIRE(s.azimuthDeg == 180);
}

TEST_CASE("RotatorLineParser parses a bare 3-digit reply from a common clone/emulator", "[hardware][rotator]") {
    RotatorLineParser parser;
    REQUIRE(parser.ParseLine("045") == true);
    REQUIRE(parser.Current().azimuthDeg == 45);
}

TEST_CASE("RotatorLineParser parses a labelled reply", "[hardware][rotator]") {
    RotatorLineParser parser;
    REQUIRE(parser.ParseLine("AZ=270") == true);
    REQUIRE(parser.Current().azimuthDeg == 270);
}

TEST_CASE("RotatorLineParser accepts 0 and the real edge value 360", "[hardware][rotator]") {
    RotatorLineParser parser;
    REQUIRE(parser.ParseLine("+0000") == true);
    REQUIRE(parser.Current().azimuthDeg == 0);
    REQUIRE(parser.ParseLine("360") == true);
    REQUIRE(parser.Current().azimuthDeg == 360);
}

TEST_CASE("RotatorLineParser rejects lines with fewer than 3 digits (echoes/noise)", "[hardware][rotator]") {
    RotatorLineParser parser;
    REQUIRE(parser.ParseLine("") == false);
    REQUIRE(parser.ParseLine("OK") == false);
    REQUIRE(parser.ParseLine("R") == false);
    REQUIRE(parser.ParseLine("12") == false);
    REQUIRE_FALSE(parser.Current().azimuthKnown); // none of the above should have set state
}

TEST_CASE("RotatorLineParser keeps the last good reading after a rejected line", "[hardware][rotator]") {
    RotatorLineParser parser;
    REQUIRE(parser.ParseLine("090") == true);
    REQUIRE(parser.ParseLine("R") == false); // command echo, not a reply
    REQUIRE(parser.Current().azimuthDeg == 90); // unchanged, not reset
}
