#include <catch2/catch_test_macros.hpp>

#include "spectrum_spot.hpp"

using namespace hl2::gui;

TEST_CASE("a spot is new for ten seconds after it first appears", "[spots]") {
    NewSpots spots;
    CHECK(spots.Until("G4ABC 14200", 1000) == 11000);
    CHECK(spots.Until("G4ABC 14200", 9000) == 11000);                       // listed again: not new again
    CHECK(spots.Until("W1AW 14200", 9000) == 19000);
    const qint64 muchLater = 9000 + NewSpots::kForgetMs + 1;
    CHECK(spots.Until("G4ABC 14200", muchLater) == muchLater + kNewSpotPulseMs);
}

TEST_CASE("a new spot's name fades and returns, then stays steady", "[spots]") {
    const QColor blue(0, 220, 255);
    CHECK(NewSpotColour(blue, 10000, 10000) == blue);
    CHECK(NewSpotColour(blue, 0, 5) == blue);
    CHECK(NewSpotColour(blue, 10000, 10000 - 600).alpha() == 255);          // top of a pulse
    CHECK(NewSpotColour(blue, 10000, 10000 - 300).alpha() == 51);           // bottom
}
