// TX level advice and the profile chosen for each mode (2026-12-13).
#include <catch2/catch_test_macros.hpp>

#include "tx_audio_check.hpp"

using namespace hl2::gui;

TEST_CASE("Level advice waits for a condition to last", "[txcheck]") {
    TxLevelAdvisor advisor;
    CHECK(advisor.Update(0.0, 0.0, 0.0, 1000).isEmpty());          // one loud syllable
    CHECK(advisor.Update(0.0, 0.0, 0.0, 2600).startsWith("Mic too hot"));
    CHECK(advisor.Update(-10.0, 0.0, 0.0, 2700).isEmpty());
    CHECK(advisor.Update(-10.0, 14.0, 0.0, 3000).isEmpty());
    CHECK(advisor.Update(-10.0, 14.0, 0.0, 4600).startsWith("ALC"));
    advisor.Reset();
    CHECK(advisor.Update(-40.0, 0.0, 0.0, 10000).isEmpty());
    CHECK(advisor.Update(-40.0, 0.0, 0.0, 13000).isEmpty());       // a pause between sentences
    CHECK(advisor.Update(-40.0, 0.0, 0.0, 15100).startsWith("Mic very quiet"));
}

TEST_CASE("Modes are grouped for a profile each", "[txcheck]") {
    CHECK(TxProfileModeKey(1) == "ssb");
    CHECK(TxProfileModeKey(0) == "ssb");
    CHECK(TxProfileModeKey(6) == "am");
    CHECK(TxProfileModeKey(5) == "fm");
    CHECK(TxProfileModeKey(7) == "digital");
    CHECK(TxProfileModeKey(4).isEmpty());   // CW has no voice to shape
}
