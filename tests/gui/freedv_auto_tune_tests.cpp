#include <catch2/catch_test_macros.hpp>

#include "digital_filter_width.hpp"
#include "freedv_auto_tune.hpp"

using hl2::gui::FreeDvAutoTune;

TEST_CASE("FreeDV auto tune stays with a talking station and for a while after", "[freedvautotune]") {
    FreeDvAutoTune tune;
    REQUIRE(tune.KeyedUp("a", 14236000, 14100000, 0));
    CHECK_FALSE(tune.KeyedUp("b", 7177000, 14236000, 1000));   // a is still talking
    tune.Stopped("b", 2000);                                    // not the followed one
    CHECK_FALSE(tune.KeyedUp("b", 7177000, 14236000, 3000));
    tune.Stopped("a", 5000);
    CHECK_FALSE(tune.KeyedUp("b", 7177000, 14236000, 14999));
    CHECK(tune.KeyedUp("b", 7177000, 14236000, 15000));
}

TEST_CASE("FreeDV auto tune leaves the operator alone after tuning by hand", "[freedvautotune]") {
    FreeDvAutoTune tune;
    REQUIRE(tune.KeyedUp("a", 14236000, 14100000, 0));
    tune.Stopped("a", 1000);
    tune.Watch(14150000, 20000);
    CHECK_FALSE(tune.KeyedUp("b", 7177000, 14150000, 20000));   // the VFO was moved
    CHECK_FALSE(tune.KeyedUp("b", 7177000, 14150000, 79999));
    CHECK(tune.KeyedUp("b", 7177000, 14150000, 80000));
}

TEST_CASE("FreeDV auto tune notices tuning by hand before any station keys up", "[freedvautotune]") {
    FreeDvAutoTune tune;
    tune.Watch(14100000, 0);
    tune.Watch(14150000, 2000);
    CHECK_FALSE(tune.KeyedUp("a", 14236000, 14150000, 61999));
    CHECK(tune.KeyedUp("a", 14236000, 14150000, 62000));
}

TEST_CASE("The FreeDV receive filter covers the modem signal", "[freedvautotune]") {
    using namespace hl2::gui;
    const auto rade = FreeDvPassbandHz(FreeDvFilterWidthHz(1));
    CHECK(rade.first <= 750.0);
    CHECK(rade.second >= 2250.0);
    const auto narrow = FreeDvPassbandHz(FreeDvFilterWidthHz(0));
    CHECK(narrow.first <= 900.0);
    CHECK(narrow.second >= 2100.0);
    CHECK(FreeDvPassbandHz(3000.0).first == 50.0);
}
