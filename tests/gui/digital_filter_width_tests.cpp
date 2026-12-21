#include "digital_filter_width.hpp"

#include <catch2/catch_test_macros.hpp>

#include "radio_constants.hpp"

using namespace hl2::gui;

TEST_CASE("digital filter: the passband of the WSJT-X family holds all of 200 to 3000 Hz", "[gui][digitalfilter]") {
    const auto [low, high] = ComputeRxFilterEdges(hl2::wdsp::RxMode::DigU, kWsjtxFamilyWidthHz);
    CHECK(low == kDigitalPassbandLowHz);
    CHECK(low <= 200.0);
    CHECK(high >= 3000.0);
    // The usual voice width does not: it stops short of the top of an FT8 band.
    CHECK(ComputeRxFilterEdges(hl2::wdsp::RxMode::DigU, kRxFilterWidthDefaultHz).second < 3000.0);
}

TEST_CASE("digital filter: the passband in lower sideband mirrors it", "[gui][digitalfilter]") {
    const auto [low, high] = ComputeRxFilterEdges(hl2::wdsp::RxMode::DigL, kWsjtxFamilyWidthHz);
    CHECK(low <= -3000.0);
    CHECK(high == -kDigitalPassbandLowHz);
}

TEST_CASE("digital filter: SSTV holds its tones", "[gui][digitalfilter]") {
    const auto [low, high] = ComputeRxFilterEdges(hl2::wdsp::RxMode::DigU, kSstvFilterWidthHz);
    CHECK(low <= 1100.0);
    CHECK(high >= 2300.0 + 100.0);
}

TEST_CASE("digital filter: widths round up to 100 Hz and stay in range", "[gui][digitalfilter]") {
    CHECK(WidthToReachHz(2295.0) == 2400);     // 2295 + 100 - 50 = 2345, up to 2400
    CHECK(WidthToReachHz(2250.0) == 2300);
    CHECK(WidthToReachHz(100.0) == 1000);      // never narrower than 1000 Hz
    CHECK(WidthToReachHz(9000.0) == 6000);     // nor wider than 6000 Hz
}

TEST_CASE("digital filter: RTTY reaches the higher of its two tones", "[gui][digitalfilter]") {
    CHECK(RttyFilterWidthHz(2125.0, 170.0, false, false) == 2400);   // space 2295 is the higher tone
    CHECK(RttyFilterWidthHz(2125.0, 170.0, true, false) == 2200);    // reversed: mark 2125 is the higher tone
    CHECK(RttyFilterWidthHz(2125.0, 850.0, false, false) == 3100);   // wide shift 850: space at 2975
    CHECK(RttyFilterWidthHz(2125.0, 170.0, false, true) == 3200);    // searching for the tones: anywhere
    // The passband really reaches the space tone with some to spare.
    const auto [low, high] = ComputeRxFilterEdges(hl2::wdsp::RxMode::DigU, RttyFilterWidthHz(2125.0, 170.0, false, false));
    CHECK(high >= 2295.0 + 100.0);
}

TEST_CASE("digital filter: PSK follows the carrier or opens up for the search", "[gui][digitalfilter]") {
    CHECK(PskFilterWidthHz(1000.0, 31.25, true) == 3000);    // automatic search: anywhere
    CHECK(PskFilterWidthHz(1000.0, 31.25, false) == 1100);   // 1000 + 31.25 + 100 - 50 = 1081, up to 1100
    CHECK(PskFilterWidthHz(1500.0, 500.0, false) == 2100);   // PSK500 reaches a full baud rate above the carrier
    CHECK(PskFilterWidthHz(1500.0, 500.0, true) == 2100);    // the search is not used above 70 baud
}
