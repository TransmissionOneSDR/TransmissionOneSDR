#include <catch2/catch_test_macros.hpp>

#include "../../app/hl2_gui/waiting_spot_speech.hpp"

using namespace hl2::gui;

namespace {
SpotToSpeak Spot(const char* call) { return {call, 14195.0, "USB", "W3LPL", "20M"}; }
} // namespace

TEST_CASE("Spoken spots: a spot waits while speech is busy and is then given once", "[gui][spotspeech]") {
    WaitingSpotSpeech waiting;
    CHECK_FALSE(waiting.Take(100000, 0, 5000, false));
    waiting.Offer(Spot("K1ABC"), 100000);
    CHECK_FALSE(waiting.Take(100000, 90000, 5000, true));   // something is being spoken
    CHECK(waiting.Waiting());
    const auto spot = waiting.Take(112000, 90000, 5000, false);
    REQUIRE(spot);
    CHECK(spot->call == "K1ABC");
    CHECK_FALSE(waiting.Waiting());
    CHECK_FALSE(waiting.Take(120000, 112000, 5000, false));
}

TEST_CASE("Spoken spots: the minimum gap delays a spot and no longer drops it", "[gui][spotspeech]") {
    WaitingSpotSpeech waiting;
    waiting.Offer(Spot("K1ABC"), 101000);
    CHECK_FALSE(waiting.Take(101000, 100000, 5000, false));
    CHECK_FALSE(waiting.Take(104999, 100000, 5000, false));
    CHECK(waiting.Take(105000, 100000, 5000, false));
}

TEST_CASE("Spoken spots: only the newest spot waits", "[gui][spotspeech]") {
    WaitingSpotSpeech waiting;
    waiting.Offer(Spot("K1ABC"), 100000);
    waiting.Offer(Spot("G4XYZ"), 103000);
    const auto spot = waiting.Take(110000, 0, 5000, false);
    REQUIRE(spot);
    CHECK(spot->call == "G4XYZ");
    CHECK_FALSE(waiting.Take(130000, 110000, 5000, false));   // the one it replaced is gone
}

TEST_CASE("Spoken spots: one that has waited over a minute is not spoken", "[gui][spotspeech]") {
    WaitingSpotSpeech waiting;
    waiting.Offer(Spot("K1ABC"), 100000);
    CHECK_FALSE(waiting.Take(150000, 0, 5000, true));
    CHECK_FALSE(waiting.Take(160001, 0, 5000, false));
    CHECK_FALSE(waiting.Waiting());
}
