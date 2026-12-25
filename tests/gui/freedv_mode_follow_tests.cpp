#include <catch2/catch_test_macros.hpp>

#include "freedv_mode_follow.hpp"

using hl2::gui::FreeDvVersionForReporterMode;

TEST_CASE("FreeDV Reporter mode names map to the program's FreeDV versions", "[gui][freedv]") {
    CHECK(FreeDvVersionForReporterMode("RADE") == 1);
    CHECK(FreeDvVersionForReporterMode("RADEV1") == 1);
    CHECK(FreeDvVersionForReporterMode("RADE V1") == 1);
    CHECK(FreeDvVersionForReporterMode("rade_v1") == 1);
    CHECK(FreeDvVersionForReporterMode("RADEV2") == 2);
    CHECK(FreeDvVersionForReporterMode("RADE V2") == 2);
    CHECK(FreeDvVersionForReporterMode("FreeDV 1600") == 0);
    CHECK(FreeDvVersionForReporterMode("1600") == 0);
}

TEST_CASE("FreeDV Reporter modes the program does not have are left alone", "[gui][freedv]") {
    CHECK(FreeDvVersionForReporterMode("700D") == -1);
    CHECK(FreeDvVersionForReporterMode("700E") == -1);
    CHECK(FreeDvVersionForReporterMode("2020") == -1);
    CHECK(FreeDvVersionForReporterMode("RADEV3") == -1);
    CHECK(FreeDvVersionForReporterMode("") == -1);
}
