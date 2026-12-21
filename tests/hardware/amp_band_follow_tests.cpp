#include <catch2/catch_test_macros.hpp>

#include "hl2/hardware/amp_band_follow.hpp"

using hl2::hardware::AmplifierBandFollower;
using hl2::hardware::AmplifierBandForHz;

TEST_CASE("amplifier band for a frequency, with 11 m on the 10 m filter", "[hardware][ampfollow]") {
    CHECK(AmplifierBandForHz(27'555'000) == 9);
    CHECK(AmplifierBandForHz(28'400'000) == 9);
    CHECK(AmplifierBandForHz(24'940'000) == 8);
    CHECK(AmplifierBandForHz(1'900'000) == 1);
    CHECK(AmplifierBandForHz(6'070'000) == 0);
    CHECK(AmplifierBandForHz(50'150'000) == 0);
}

TEST_CASE("an amplifier in operate on another band than the transmit frequency is caught", "[hardware][ampfollow]") {
    using hl2::hardware::AmplifierWouldBeOnWrongBand;
    CHECK(AmplifierWouldBeOnWrongBand(true, 14'074'000, 3));        // 20 m with the amplifier on 40 m
    CHECK_FALSE(AmplifierWouldBeOnWrongBand(true, 14'074'000, 5));  // same band
    CHECK_FALSE(AmplifierWouldBeOnWrongBand(false, 14'074'000, 3)); // standby: bypassed
    CHECK_FALSE(AmplifierWouldBeOnWrongBand(true, 27'265'000, 9));  // 11 m uses the 10 m filter
    CHECK_FALSE(AmplifierWouldBeOnWrongBand(true, 14'074'000, 0));  // not reported yet
    CHECK_FALSE(AmplifierWouldBeOnWrongBand(true, 6'070'000, 3));   // a frequency the amplifier has no band for
}

TEST_CASE("the amplifier follows once the band holds still", "[hardware][ampfollow]") {
    AmplifierBandFollower follow;
    CHECK_FALSE(follow.Update(9, 5, false, 10'000));
    CHECK(follow.Update(9, 5, false, 10'600) == 9);
    CHECK_FALSE(follow.Update(9, 5, false, 10'900));   // waiting for it to report the change
    CHECK_FALSE(follow.Update(9, 9, false, 11'200));
    CHECK_FALSE(follow.Failed());
}

TEST_CASE("nothing is sent while transmitting, on an unknown band or before the amplifier reports", "[hardware][ampfollow]") {
    AmplifierBandFollower follow;
    CHECK_FALSE(follow.Update(9, 8, true, 0));
    CHECK_FALSE(follow.Update(9, 8, true, 60'000));
    CHECK(follow.Update(9, 8, false, 60'300) == 9);   // as soon as it is back in receive
    CHECK_FALSE(follow.Update(0, 8, false, 90'000));
    CHECK_FALSE(follow.Update(9, 0, false, 99'000));
}

TEST_CASE("an amplifier that will not change is given up on and reported", "[hardware][ampfollow]") {
    AmplifierBandFollower follow;
    int sent = 0;
    for (std::int64_t now = 0; now <= 20'000; now += 300) sent += follow.Update(9, 8, false, now).has_value() ? 1 : 0;
    CHECK(sent == AmplifierBandFollower::kMaxTries);
    CHECK(follow.Failed());
    CHECK(follow.Update(9, 7, false, 21'000) == 9);   // it moved: tried again
    CHECK_FALSE(follow.Failed());
}
