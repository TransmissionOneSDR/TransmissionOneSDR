#include <catch2/catch_test_macros.hpp>

#include "rit_retune.hpp"

using hl2::gui::RitRetunedTo;

TEST_CASE("RIT tells a retune from its own offset", "[offset]") {
    CHECK_FALSE(RitRetunedTo(14'200'000, 14'200'000, 0));
    CHECK_FALSE(RitRetunedTo(14'200'120, 14'200'000, 120));
    CHECK_FALSE(RitRetunedTo(14'199'850, 14'200'000, -150));
    CHECK(RitRetunedTo(7'100'000, 14'200'000, 120) == 7'100'000u);  // band change
    CHECK(RitRetunedTo(14'201'120, 14'200'000, 120) == 14'201'120u); // one tuning step
}
