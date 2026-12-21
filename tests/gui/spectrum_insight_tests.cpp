#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "spectrum_insight.hpp"

using namespace hl2::gui;

TEST_CASE("FindInsightPeaks returns the strongest distinct peaks above the noise", "[gui][insight]") {
    std::vector<float> db(512, -120.0f);
    db[100] = -50.0f;
    db[104] = -52.0f; // a neighbour of the first peak: must not become its own marker
    db[300] = -70.0f;
    db[450] = -90.0f;
    const auto peaks = FindInsightPeaks(db, 2);
    REQUIRE(peaks.size() == 2);
    REQUIRE(peaks[0].index == 100);
    REQUIRE(peaks[1].index == 300);
    REQUIRE(FindInsightPeaks(db, 10).size() == 3);
}

TEST_CASE("FindInsightPeaks finds nothing on a flat or too-short trace", "[gui][insight]") {
    REQUIRE(FindInsightPeaks(std::vector<float>(512, -120.0f), 4).empty());
    REQUIRE(FindInsightPeaks(std::vector<float>(5, -50.0f), 4).empty());
    REQUIRE(FindInsightPeaks(std::vector<float>(512, -120.0f), 0).empty());
}

TEST_CASE("Peak hold keeps the highest level, follows the signal sideways and lets go after the hold time", "[gui][insight]") {
    InsightPeakHold hold;
    // t=0: a strong peak at 100.
    auto out = hold.Update({{100, -50.0f}}, 0.0, 3.0, 5, 4);
    REQUIRE(out.size() == 1);
    REQUIRE(out[0].db == -50.0f);
    // t=1: the signal weakens and drifts to 102 - the marker keeps -50 and follows the position.
    out = hold.Update({{102, -70.0f}}, 1.0, 3.0, 5, 4);
    REQUIRE(out.size() == 1);
    REQUIRE(out[0].db == -50.0f);
    REQUIRE(out[0].index == 102);
    // t=2: the signal is gone entirely - the marker stays for the hold time.
    out = hold.Update({}, 2.0, 3.0, 5, 4);
    REQUIRE(out.size() == 1);
    REQUIRE(out[0].db == -50.0f);
    // t=3.5: the hold has run out and nothing was seen since t=1 - gone.
    out = hold.Update({}, 4.5, 3.0, 5, 4);
    REQUIRE(out.empty());
}

TEST_CASE("Peak hold drops to the current level when the held level expires while the signal is still there", "[gui][insight]") {
    InsightPeakHold hold;
    hold.Update({{100, -50.0f}}, 0.0, 2.0, 5, 4);
    auto out = hold.Update({{100, -80.0f}}, 1.0, 2.0, 5, 4);
    REQUIRE(out[0].db == -50.0f);
    out = hold.Update({{100, -80.0f}}, 2.5, 2.0, 5, 4);
    REQUIRE(out[0].db == -80.0f);
    // A new high takes over immediately.
    out = hold.Update({{100, -40.0f}}, 3.0, 2.0, 5, 4);
    REQUIRE(out[0].db == -40.0f);
}

TEST_CASE("Peak hold with a zero hold time is just the current peaks, strongest limited to the count", "[gui][insight]") {
    InsightPeakHold hold;
    auto out = hold.Update({{10, -60.0f}, {200, -50.0f}, {300, -70.0f}}, 0.0, 0.0, 5, 2);
    REQUIRE(out.size() == 2);
    out = hold.Update({}, 1.0, 0.0, 5, 2);
    REQUIRE(out.empty());
}

TEST_CASE("Peak hold keeps separate markers for separate signals and orders them by held level", "[gui][insight]") {
    InsightPeakHold hold;
    hold.Update({{100, -60.0f}, {400, -50.0f}}, 0.0, 3.0, 5, 4);
    auto out = hold.Update({{100, -60.0f}}, 1.0, 3.0, 5, 4); // the second signal stopped
    REQUIRE(out.size() == 2);
    REQUIRE(out[0].index == 400); // still held, strongest first
    REQUIRE(out[1].index == 100);
}
