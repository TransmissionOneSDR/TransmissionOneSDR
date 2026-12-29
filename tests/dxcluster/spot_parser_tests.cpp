#include <catch2/catch_test_macros.hpp>

#include "hl2/dxcluster/spot_parser.hpp"

using namespace hl2::dxcluster;

// Static-fixture tests only - no network, no ClusterConnection involved.
// Line shapes below are real DXSpider telnet formats (captured this
// session, see the project plan's own remarks), not invented.

TEST_CASE("TryParseLiveSpot parses a normal DX de line", "[dxcluster]") {
    auto spot = SpotParser::TryParseLiveSpot("DX de G4ABC:    14195.0  W1AW         CQ CQ DX                 1234Z");
    REQUIRE(spot.has_value());
    CHECK(spot->spotter == "G4ABC");
    CHECK(spot->dx == "W1AW");
    CHECK(spot->freqKhz == 14195.0);
    CHECK(spot->comment == "CQ CQ DX");
    CHECK(spot->band == "20M");
    CHECK(spot->time == "1234");
}

TEST_CASE("TryParseLiveSpot handles a spotter with no trailing colon", "[dxcluster]") {
    auto spot = SpotParser::TryParseLiveSpot("DX de M0XYZ  7074.0  DL1ABC       FT8                        0959Z");
    REQUIRE(spot.has_value());
    CHECK(spot->spotter == "M0XYZ");
    CHECK(spot->mode == "FT8");
    CHECK(spot->band == "40M");
}

TEST_CASE("TryParseLiveSpot rejects a line that isn't a DX de line", "[dxcluster]") {
    CHECK_FALSE(SpotParser::TryParseLiveSpot("Talk to SYSOP on channel 1 for help").has_value());
    CHECK_FALSE(SpotParser::TryParseLiveSpot("").has_value());
}

TEST_CASE("TryParseLiveSpot rejects a frequency below 100 kHz", "[dxcluster]") {
    CHECK_FALSE(SpotParser::TryParseLiveSpot("DX de G4ABC:    14.0  W1AW         CQ                        1234Z").has_value());
}

TEST_CASE("TryParseLiveSpot without trailing Z still normalizes time", "[dxcluster]") {
    auto spot = SpotParser::TryParseLiveSpot("DX de G4ABC:    14195.0  W1AW         CQ                        834");
    REQUIRE(spot.has_value());
    CHECK(spot->time == "0834");
}

TEST_CASE("TryParseHistorySpot parses a sh/dx line", "[dxcluster]") {
    auto spot = SpotParser::TryParseHistorySpot("14195.0  W1AW         1-Jan-2026   1234Z  CQ CQ DX             <G4ABC>");
    REQUIRE(spot.has_value());
    CHECK(spot->spotter == "G4ABC");
    CHECK(spot->dx == "W1AW");
    CHECK(spot->freqKhz == 14195.0);
    CHECK(spot->comment == "CQ CQ DX");
    CHECK(spot->band == "20M");
    CHECK(spot->time == "1234");
}

TEST_CASE("TryParseHistorySpot rejects a line missing the trailing <SPOTTER>", "[dxcluster]") {
    CHECK_FALSE(SpotParser::TryParseHistorySpot("14195.0  W1AW         1-Jan-2026   1234Z  CQ CQ DX").has_value());
}

TEST_CASE("TryParseLiveSpot rejects what looks like a history line and vice versa", "[dxcluster]") {
    CHECK_FALSE(SpotParser::TryParseLiveSpot("14195.0  W1AW         1-Jan-2026   1234Z  CQ CQ DX             <G4ABC>").has_value());
    CHECK_FALSE(SpotParser::TryParseHistorySpot("DX de G4ABC:    14195.0  W1AW         CQ CQ DX                 1234Z").has_value());
}

TEST_CASE("DetectMode trusts an explicit comment keyword first", "[dxcluster]") {
    CHECK(SpotParser::DetectMode(14074.0, "FT8 CQ") == "FT8");
    CHECK(SpotParser::DetectMode(7074.0, "RTTY contest") == "RTTY");
    CHECK(SpotParser::DetectMode(21000.0, "CW QRP") == "CW");
    CHECK(SpotParser::DetectMode(14200.0, "USB net") == "USB");
    CHECK(SpotParser::DetectMode(3700.0, "LSB") == "LSB");
}

TEST_CASE("DetectMode's bare SSB falls back to LSB below 10MHz, USB at/above", "[dxcluster]") {
    CHECK(SpotParser::DetectMode(3700.0, "SSB") == "LSB");
    CHECK(SpotParser::DetectMode(14200.0, "SSB") == "USB");
    CHECK(SpotParser::DetectMode(10000.0, "SSB") == "USB");
}

TEST_CASE("DetectMode falls back to a known digital-mode frequency table", "[dxcluster]") {
    CHECK(SpotParser::DetectMode(14074.0, "") == "FT8");
    CHECK(SpotParser::DetectMode(14080.0, "") == "FT4");
    CHECK(SpotParser::DetectMode(14095.6, "") == "WSPR");
    CHECK(SpotParser::DetectMode(14076.0, "") == "JT65");
}

TEST_CASE("DetectMode's 11M freeband heuristic picks AM inside the AM sub-band, USB elsewhere", "[dxcluster]") {
    // 26965-27405 kHz is the AM-convention freeband sub-range; outside it
    // (but still in the wider 26500-27995 freeband window) is USB unless
    // the comment says SSB explicitly.
    CHECK(SpotParser::DetectMode(27185.0, "") == "AM");
    CHECK(SpotParser::DetectMode(27555.0, "") == "USB");
    CHECK(SpotParser::DetectMode(26700.0, "") == "USB");
    CHECK(SpotParser::DetectMode(27185.0, "SSB net") == "USB");
}

TEST_CASE("DetectMode's last-resort default follows where in the band the frequency is", "[dxcluster]") {
    CHECK(SpotParser::DetectMode(3500.0, "") == "CW");
    CHECK(SpotParser::DetectMode(21300.0, "") == "USB");
    // Phone parts of the bands below 10 MHz are LSB, not CW (the bug: clicking an LSB station switched the receiver to CW).
    CHECK(SpotParser::DetectMode(3780.0, "") == "LSB");
    CHECK(SpotParser::DetectMode(7150.0, "") == "LSB");
    CHECK(SpotParser::DetectMode(1850.0, "") == "LSB");
    CHECK(SpotParser::DetectMode(7020.0, "") == "CW");
    CHECK(SpotParser::DetectMode(10120.0, "") == "CW");
    CHECK(SpotParser::DetectMode(14250.0, "") == "USB");
}

TEST_CASE("FreqToBand maps every real HF/11M band range, and OTH outside all of them", "[dxcluster]") {
    CHECK(SpotParser::FreqToBand(1900.0) == "160M");
    CHECK(SpotParser::FreqToBand(3700.0) == "80M");
    CHECK(SpotParser::FreqToBand(7100.0) == "40M");
    CHECK(SpotParser::FreqToBand(10120.0) == "30M");
    CHECK(SpotParser::FreqToBand(14200.0) == "20M");
    CHECK(SpotParser::FreqToBand(18100.0) == "17M");
    CHECK(SpotParser::FreqToBand(21200.0) == "15M");
    CHECK(SpotParser::FreqToBand(24930.0) == "12M");
    CHECK(SpotParser::FreqToBand(28400.0) == "10M");
    CHECK(SpotParser::FreqToBand(27185.0) == "11M");
    CHECK(SpotParser::FreqToBand(25700.0) == "11M"); // widened freeband floor, not just the CB-only 26965-27405 slice
    CHECK(SpotParser::FreqToBand(500.0) == "OTH");
    CHECK(SpotParser::FreqToBand(30000.0) == "OTH");
}

TEST_CASE("NormalizeTime zero-pads and strips a trailing Z", "[dxcluster]") {
    CHECK(SpotParser::NormalizeTime("1234Z") == "1234");
    CHECK(SpotParser::NormalizeTime("1234") == "1234");
    CHECK(SpotParser::NormalizeTime("834") == "0834");
    // Fewer than 3 digits doesn't match the DigitsOnly
    // pattern (^\d{3,4}$) either - not a gap.
    CHECK(SpotParser::NormalizeTime("34") == "");
    CHECK(SpotParser::NormalizeTime("notatime") == "");
}

TEST_CASE("DetectMode only counts whole words in the comment", "[dxcluster]") {
    // Words that merely contain AM, FM or CW must not set a mode.
    CHECK(SpotParser::DetectMode(7150.0, "BEAMING TO EU TEAM") == "LSB");
    CHECK(SpotParser::DetectMode(3780.0, "FMA NET") == "LSB");
    CHECK(SpotParser::DetectMode(14250.0, "NEWCW") == "USB");
    // Whole words, and a word followed by a number, still count.
    CHECK(SpotParser::DetectMode(7150.0, "AM net") == "AM");
    CHECK(SpotParser::DetectMode(14050.0, "cw599") == "CW");
    CHECK(SpotParser::DetectMode(14070.0, "PSK31 CQ") == "PSK");
}

TEST_CASE("AgeMinutes counts back from the time now, across midnight", "[dxcluster]") {
    using namespace std::chrono;
    const auto at = [](int h, int m) { return system_clock::time_point(hours(24 * 20000 + h) + minutes(m)); };
    CHECK(SpotParser::AgeMinutes("1200", at(12, 0)) == 0);
    CHECK(SpotParser::AgeMinutes("1145", at(12, 0)) == 15);
    CHECK(SpotParser::AgeMinutes("2350", at(0, 5)) == 15);
    CHECK(SpotParser::AgeMinutes("1203", at(12, 0)) == 0);   // the spotter's clock a little ahead
    CHECK(SpotParser::AgeMinutes("", at(12, 0)) == -1);
    CHECK(SpotParser::AgeMinutes("2461", at(12, 0)) == -1);
    CHECK(SpotParser::AgeMinutes("12a0", at(12, 0)) == -1);
}
