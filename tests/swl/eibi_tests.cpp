#include <catch2/catch_test_macros.hpp>

#include "hl2/swl/eibi.hpp"

using namespace hl2::swl;

TEST_CASE("EiBi schedule lines parse and bad lines are skipped", "[swl]") {
    const char* text =
        "kHz;Time(UTC);Days;ITU;Station;Lng;Target;Remarks;P;Start;Stop;\r\n"
        "5850;1500-1600;;CHN;China Radio Intl;E;NAm;;1;;;\r\n"
        "9570;2300-0100;Mo-Fr;USA;Voice of Somewhere;S;LAm;;1;0330;1025;\r\n"
        "garbage line\r\n"
        "6000;9999-0000;;X;Bad time;E;;;;;\r\n";
    const auto entries = ParseEibiCsv(text);
    REQUIRE(entries.size() == 2);
    CHECK(entries[0].khz == 5850.0);
    CHECK(entries[0].startMinute == 15 * 60);
    CHECK(entries[0].endMinute == 16 * 60);
    CHECK(entries[0].station == "China Radio Intl");
    CHECK(entries[0].target == "NAm");
    CHECK(entries[0].dayMask == 0x7F);
    CHECK(entries[1].dayMask == 0x1F); // Monday to Friday
    CHECK(entries[1].seasonStart == 330);
    CHECK(entries[1].seasonStop == 1025);
}

TEST_CASE("EiBi on-air test handles times, overnight, days and seasons", "[swl]") {
    EibiEntry e;
    e.startMinute = 15 * 60;
    e.endMinute = 16 * 60;
    CHECK(IsOnAir(e, 2, 6, 1, 15 * 60));
    CHECK(IsOnAir(e, 2, 6, 1, 15 * 60 + 59));
    CHECK_FALSE(IsOnAir(e, 2, 6, 1, 16 * 60));
    CHECK_FALSE(IsOnAir(e, 2, 6, 1, 14 * 60 + 59));

    EibiEntry night;
    night.startMinute = 23 * 60;
    night.endMinute = 60;
    night.dayMask = 0x01; // Mondays only
    CHECK(IsOnAir(night, 0, 6, 1, 23 * 60 + 30)); // Monday evening
    CHECK(IsOnAir(night, 1, 6, 2, 30));           // Tuesday 00:30 is still the Monday broadcast
    CHECK_FALSE(IsOnAir(night, 0, 6, 1, 30));     // Monday 00:30 belongs to Sunday's line
    CHECK_FALSE(IsOnAir(night, 1, 6, 2, 23 * 60 + 30));

    EibiEntry summer = e;
    summer.seasonStart = 330;
    summer.seasonStop = 1025;
    CHECK(IsOnAir(summer, 2, 7, 1, 15 * 60 + 5));
    CHECK_FALSE(IsOnAir(summer, 2, 12, 1, 15 * 60 + 5));
}

TEST_CASE("EiBi season file names follow the March and October clock changes", "[swl]") {
    CHECK(EibiSeasonFileName(2026, 10, 29) == "sked-b26.csv"); // last Sunday of October 2026 is the 25th
    CHECK(EibiSeasonFileName(2026, 10, 24) == "sked-a26.csv");
    CHECK(EibiSeasonFileName(2026, 7, 1) == "sked-a26.csv");
    CHECK(EibiSeasonFileName(2027, 1, 10) == "sked-b26.csv");
    CHECK(EibiSeasonFileName(2026, 3, 28) == "sked-b25.csv"); // last Sunday of March 2026 is the 29th
    CHECK(EibiSeasonFileName(2026, 3, 29) == "sked-a26.csv");
}

TEST_CASE("EiBi language codes become readable names", "[swl]") {
    CHECK(LanguageName("E") == "English");
    CHECK(LanguageName("F,E") == "French, English");
    CHECK(LanguageName("-CW") == "Morse code");
    CHECK(LanguageName("XYZ") == "XYZ");
    CHECK(LanguageName("") == "");
}
