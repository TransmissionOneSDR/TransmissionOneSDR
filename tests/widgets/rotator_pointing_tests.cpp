#include <catch2/catch_test_macros.hpp>

#include "rotator_pointing.hpp"

using namespace hl2::gui;

TEST_CASE("Grid squares are told from call signs") {
    CHECK(LooksLikeGrid("FN31"));
    CHECK(LooksLikeGrid("io91wm"));
    CHECK_FALSE(LooksLikeGrid("K1ABC"));
    CHECK_FALSE(LooksLikeGrid("VK"));
}

TEST_CASE("The sender of a decoded message") {
    CHECK(DecodeSender("CQ K1ABC FN42").call == "K1ABC");
    CHECK(DecodeSender("CQ K1ABC FN42").grid == "FN42");
    CHECK(DecodeSender("CQ DX VK3XYZ QF22").call == "VK3XYZ");
    CHECK(DecodeSender("G4XYZ K1ABC -12").call == "K1ABC");
    CHECK(DecodeSender("G4XYZ K1ABC RR73").grid.isEmpty());
    CHECK(DecodeSender("TNX BOB 73 GL").call.isEmpty());
}

TEST_CASE("A grid square gives a bearing and a long path") {
    const HomePosition home = std::make_pair(51.5, 0.0);
    const auto east = FindPointTarget({QString(), "PM95", QString()}, home);   // Tokyo
    REQUIRE(east);
    CHECK(east->bearingDeg > 25.0);
    CHECK(east->bearingDeg < 40.0);
    CHECK(LongPath(30) == 210);
    CHECK(LongPath(200) == 20);
    CHECK_FALSE(FindPointTarget({}, home));
}

TEST_CASE("A town can be typed to point at") {
    const PlaceList places("London\t51.51\t-0.13\tGB\t8900000\nLondon\t42.98\t-81.25\tCA\t380000\n"
                           "S\xc3\xa3o Paulo\t-23.55\t-46.63\tBR\t12000000\nOslo\t59.91\t10.75\tNO\t700000\n");
    CHECK(places.Find("london")->name == "London, United Kingdom");   // the largest
    CHECK(places.Find("London, Canada")->name == "London, Canada");
    CHECK(places.Find("london, ca")->name == "London, Canada");
    CHECK(places.Find("sao paulo"));                                  // accents do not matter
    CHECK(places.Find("Lond"));
    CHECK_FALSE(places.Find("Lo"));
    CHECK_FALSE(places.Find("Atlantis"));

    const HomePosition home = std::make_pair(51.5, 0.0);
    const auto oslo = FindTypedTarget("Oslo", "", places, home);
    REQUIRE(oslo);
    CHECK(oslo->place == "Oslo, Norway");
    CHECK(oslo->distance.bearingDeg > 25.0);
    CHECK(oslo->distance.bearingDeg < 45.0);
    const auto grid = FindTypedTarget("PM95", "", places, home);
    REQUIRE(grid);
    CHECK(grid->place.isEmpty());
    CHECK_FALSE(FindTypedTarget("Oslo", "", places, std::nullopt));
}
