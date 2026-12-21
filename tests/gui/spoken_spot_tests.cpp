#include <catch2/catch_test_macros.hpp>

#include "spoken_spot.hpp"

using namespace hl2::gui;

TEST_CASE("spoken welcome: the callsign in the phonetic alphabet, then the welcome", "[spoken]") {
    CHECK(WelcomePhrase("k1abc") == "Kilo One Alpha Bravo Charlie, welcome to Transmission One SDR.");
    CHECK(WelcomePhrase("") == "Welcome to Transmission One SDR.");
    CHECK(WelcomePhrase(" - ") == "Welcome to Transmission One SDR.");
}

TEST_CASE("spoken spots: callsigns are said in the phonetic alphabet", "[spoken]") {
    CHECK(SpokenCallsign("K1ABC") == "Kilo One Alpha Bravo Charlie");
    CHECK(SpokenCallsign("w1aw") == "Whiskey One Alpha Whiskey");
    CHECK(SpokenCallsign("DL/K1ABC") == "Delta Lima stroke Kilo One Alpha Bravo Charlie");
    CHECK(SpokenCallsign("JA1-XYZ") == "Juliett Alpha One X-ray Yankee Zulu");   // the dash is dropped
    CHECK(SpokenCallsign("").empty());
}

TEST_CASE("spoken spots: the modes that sound badly as letters are said in words", "[spoken]") {
    CHECK(SpokenMode("AM") == "Alpha Mic");
    CHECK(SpokenMode("fm") == "Fox Mic");
    CHECK(SpokenMode("USB") == "Upper Side Band");
    CHECK(SpokenMode("LSB") == "Lower Side Band");
    CHECK(SpokenMode("CW") == "CW");
    CHECK(SpokenMode("FT8") == "FT8");
}

TEST_CASE("spoken spots: the whole announcement, in the order call, country, frequency, mode, spotter", "[spoken]") {
    CHECK(NewSpotPhrase("K1ABC", std::string("United States"), 14025.0, "CW", "W1AW") ==
          "New spot. Kilo One Alpha Bravo Charlie, United States, 14.025 megahertz, CW, spotted by Whiskey One Alpha Whiskey.");
    CHECK(NewSpotPhrase("K1ABC", std::nullopt, 7100.0, "LSB", "") == "New spot. Kilo One Alpha Bravo Charlie, 7.100 megahertz, Lower Side Band.");
    CHECK(NewSpotPhrase("K1ABC", std::nullopt, 7100.0, "", "") == "New spot. Kilo One Alpha Bravo Charlie, 7.100 megahertz.");
}
