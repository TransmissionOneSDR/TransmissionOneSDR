#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "hl2/logbook/callsign_finder.hpp"
#include "hl2/logbook/dxcc_lookup.hpp"
#include "hl2/logbook/geo_math.hpp"

using namespace hl2::logbook;

TEST_CASE("DecodePhonetic turns spoken letters and digits into characters", "[logbook][callsign]") {
    REQUIRE(DecodePhonetic("Golf Four Alpha Bravo Charlie") == "G4ABC");
    REQUIRE(DecodePhonetic("delta, lima, one, alpha, bravo, charlie") == "DL1ABC");
    REQUIRE(DecodePhonetic("Whisky Niner Zulu") == "W9Z");
    REQUIRE(DecodePhonetic("G 4 A B C") == "G4ABC");
    REQUIRE(DecodePhonetic("hello there") == "");
}

TEST_CASE("FindCallsigns finds written callsigns the prefix table knows", "[logbook][callsign]") {
    REQUIRE(FindCallsigns("This is DL1ABC calling CQ") == std::vector<std::string>{"DL1ABC"});
    REQUIRE(FindCallsigns("g4abc portable, thanks") == std::vector<std::string>{"G4ABC"});
    REQUIRE(FindCallsigns("W1AW/P and K1ABC") == std::vector<std::string>{"W1AW/P", "K1ABC"});
    REQUIRE(FindCallsigns("DL1ABC, DL1ABC, DL1ABC") == std::vector<std::string>{"DL1ABC"}); // no duplicates
}

TEST_CASE("FindCallsigns ignores ordinary words, numbers and band names", "[logbook][callsign]") {
    REQUIRE(FindCallsigns("Good evening, the weather is fine and I am on 40m with 100 watts").empty());
    REQUIRE(FindCallsigns("We met on the 2nd of May at 10m and 160m, 5th time").empty());
    REQUIRE(FindCallsigns("the quick brown fox").empty());
    REQUIRE(FindCallsigns("").empty());
    REQUIRE(FindCallsigns("ABC123").empty());
}

TEST_CASE("FindCallsigns decodes phonetic callsigns", "[logbook][callsign]") {
    REQUIRE(FindCallsigns("My callsign is Golf Four Alpha Bravo Charlie, over") == std::vector<std::string>{"G4ABC"});
    REQUIRE(FindCallsigns("Delta Lima One Alpha Bravo Charlie calling") == std::vector<std::string>{"DL1ABC"});
    REQUIRE(FindCallsigns("This is Golf, Four, Alpha, Bravo, Charlie.") == std::vector<std::string>{"G4ABC"});
    REQUIRE(FindCallsigns("station Kilo One Alpha Bravo Charlie, name Mike Alpha Romeo Kilo") == std::vector<std::string>{"K1ABC"});
    // A run that is not a real callsign is not reported.
    REQUIRE(FindCallsigns("Alpha Bravo Charlie").empty());
    REQUIRE(FindCallsigns("Charlie Charlie Charlie Charlie").empty());
    // A sentence break stops the run: "... Alpha. Bravo" is two things.
    REQUIRE(FindCallsigns("Golf Four Alpha. Bravo Charlie").empty());
}

TEST_CASE("InitialBearingDeg gives compass bearings", "[logbook][geo]") {
    REQUIRE(std::abs(InitialBearingDeg(0, 0, 10, 0) - 0.0) < 1e-6);      // due north
    REQUIRE(std::abs(InitialBearingDeg(0, 0, 0, 10) - 90.0) < 1e-6);     // due east
    REQUIRE(std::abs(InitialBearingDeg(10, 0, 0, 0) - 180.0) < 1e-6);    // due south
    REQUIRE(std::abs(InitialBearingDeg(0, 10, 0, 0) - 270.0) < 1e-6);    // due west
    // London to New York is about 288 degrees at the start.
    const double b = InitialBearingDeg(51.5, -0.12, 40.7, -74.0);
    REQUIRE(b > 285.0);
    REQUIRE(b < 292.0);
}
