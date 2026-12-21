#include <catch2/catch_test_macros.hpp>

#include "hl2/hardware/antenna_band_mapper.hpp"

using namespace hl2::hardware;

TEST_CASE("FreqHzToBand maps every real band edge to its real 1-10 protocol number", "[hardware][antenna]") {
    REQUIRE(FreqHzToBand(1'900'000) == 1);  // 160m
    REQUIRE(FreqHzToBand(3'750'000) == 2);  // 80m
    REQUIRE(FreqHzToBand(7'200'000) == 3);  // 40m
    REQUIRE(FreqHzToBand(10'136'000) == 4); // 30m
    REQUIRE(FreqHzToBand(14'250'000) == 5); // 20m
    REQUIRE(FreqHzToBand(18'140'000) == 6); // 17m
    REQUIRE(FreqHzToBand(21'300'000) == 7); // 15m
    REQUIRE(FreqHzToBand(24'950'000) == 8); // 12m
    REQUIRE(FreqHzToBand(28'400'000) == 9); // 10m
    REQUIRE(FreqHzToBand(27'185'000) == 10); // 11m/CB
}

TEST_CASE("FreqHzToBand returns 0 for a frequency outside every band", "[hardware][antenna]") {
    REQUIRE(FreqHzToBand(0) == 0);
    REQUIRE(FreqHzToBand(2'500'000) == 0); // between 160m and 80m
    REQUIRE(FreqHzToBand(100'000'000) == 0);
}

TEST_CASE("FreqHzToBand is inclusive at each band's exact edges", "[hardware][antenna]") {
    REQUIRE(FreqHzToBand(1'800'000) == 1);
    REQUIRE(FreqHzToBand(2'000'000) == 1);
    REQUIRE(FreqHzToBand(28'000'000) == 9);
    REQUIRE(FreqHzToBand(29'700'000) == 9);
}
