#include <catch2/catch_test_macros.hpp>

#include "ft_qso_tracker.hpp"

using namespace hl2::gui;
using namespace hl2::ft8;

namespace {
StandardMessageFields Msg(const std::string& call1, const std::string& call2, const std::string& gridOrReport,
                           bool ackR = false) {
    StandardMessageFields f;
    f.call1 = call1;
    f.call2 = call2;
    f.gridOrReport = gridOrReport;
    f.ackR = ackR;
    return f;
}
} // namespace

TEST_CASE("FtQsoTracker ignores traffic not addressed to us", "[ft][qso]") {
    FtQsoTracker tracker("K1JT");
    // Two other stations working each other - never our own QSO.
    CHECK(!tracker.OnDecode(Msg("W1AW", "K9AN", "FN20")).has_value());
    CHECK(!tracker.OnDecode(Msg("W1AW", "K9AN", "73")).has_value());
}

TEST_CASE("FtQsoTracker completes on RRR/RR73/73 addressed to us, carrying the grid learned earlier", "[ft][qso]") {
    for (const std::string& closingToken : {std::string("RRR"), std::string("RR73"), std::string("73")}) {
        FtQsoTracker tracker("K1JT");
        CHECK(!tracker.OnDecode(Msg("K1JT", "W1AW", "FN31")).has_value()); // they send us their grid first
        const auto result = tracker.OnDecode(Msg("K1JT", "W1AW", closingToken));
        REQUIRE(result.has_value());
        CHECK(result->theirCall == "W1AW");
        CHECK(result->theirGrid == "FN31");
    }
}

TEST_CASE("FtQsoTracker still completes without ever having learned a grid", "[ft][qso]") {
    FtQsoTracker tracker("K1JT");
    const auto result = tracker.OnDecode(Msg("K1JT", "W1AW", "73"));
    REQUIRE(result.has_value());
    CHECK(result->theirCall == "W1AW");
    CHECK(result->theirGrid.empty());
}

TEST_CASE("FtQsoTracker treats \"RR73\" as the closing token, not a grid - regression for a real bug found while "
          "testing",
          "[ft][qso]") {
    // "RR73" is shape-ambiguous with a real Maidenhead grid (R is a valid
    // grid-field letter, 7/3 are valid grid digits) - caught by this
    // exact test failing during initial implementation, when the closing-
    // token check ran AFTER the grid-shape check instead of before it.
    FtQsoTracker tracker("K1JT");
    const auto result = tracker.OnDecode(Msg("K1JT", "W1AW", "RR73"));
    REQUIRE(result.has_value());
    CHECK(result->theirCall == "W1AW");
}

TEST_CASE("FtQsoTracker doesn't complete on a plain signal report", "[ft][qso]") {
    FtQsoTracker tracker("K1JT");
    CHECK(!tracker.OnDecode(Msg("K1JT", "W1AW", "-10")).has_value());
    CHECK(!tracker.OnDecode(Msg("K1JT", "W1AW", "-10", /*ackR=*/true)).has_value());
}

TEST_CASE("FtQsoTracker tracks multiple other stations' in-progress exchanges independently", "[ft][qso]") {
    FtQsoTracker tracker("K1JT");
    CHECK(!tracker.OnDecode(Msg("K1JT", "W1AW", "FN31")).has_value());
    CHECK(!tracker.OnDecode(Msg("K1JT", "K9AN", "EN50")).has_value());
    const auto first = tracker.OnDecode(Msg("K1JT", "K9AN", "73"));
    REQUIRE(first.has_value());
    CHECK(first->theirCall == "K9AN");
    CHECK(first->theirGrid == "EN50");
    const auto second = tracker.OnDecode(Msg("K1JT", "W1AW", "RRR"));
    REQUIRE(second.has_value());
    CHECK(second->theirCall == "W1AW");
    CHECK(second->theirGrid == "FN31");
}

TEST_CASE("FtQsoTracker does nothing before SetMyCall/the constructor is given a real callsign", "[ft][qso]") {
    FtQsoTracker tracker; // default-constructed, empty call
    CHECK(!tracker.OnDecode(Msg("", "W1AW", "73")).has_value());
    tracker.SetMyCall("K1JT");
    CHECK(tracker.OnDecode(Msg("K1JT", "W1AW", "73")).has_value());
}

TEST_CASE("FtQsoTracker::Reset clears in-progress grid state", "[ft][qso]") {
    FtQsoTracker tracker("K1JT");
    CHECK(!tracker.OnDecode(Msg("K1JT", "W1AW", "FN31")).has_value());
    tracker.Reset();
    const auto result = tracker.OnDecode(Msg("K1JT", "W1AW", "73"));
    REQUIRE(result.has_value());
    CHECK(result->theirGrid.empty()); // the grid learned before Reset() is gone
}

TEST_CASE("FtQsoTracker::SetMyCall to a different call resets in-progress state", "[ft][qso]") {
    FtQsoTracker tracker("K1JT");
    CHECK(!tracker.OnDecode(Msg("K1JT", "W1AW", "FN31")).has_value());
    tracker.SetMyCall("W9XYZ"); // e.g. the operator edited "My Call" mid-session
    CHECK(!tracker.OnDecode(Msg("K1JT", "W1AW", "73")).has_value()); // no longer addressed to us at all
}
