#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "solar_position.hpp"

using namespace hl2::gui;

TEST_CASE("ComputeSubsolarPoint's declination peaks near +23.44 degrees at the June solstice", "[gui][solar]") {
    const auto point = ComputeSubsolarPoint(/*dayOfYear=*/172, /*utcHours=*/12.0); // ~June 21
    CHECK(point.latitudeDeg == Catch::Approx(23.44).margin(0.5));
}

TEST_CASE("ComputeSubsolarPoint's declination troughs near -23.44 degrees at the December solstice", "[gui][solar]") {
    const auto point = ComputeSubsolarPoint(/*dayOfYear=*/355, /*utcHours=*/12.0); // ~December 21
    CHECK(point.latitudeDeg == Catch::Approx(-23.44).margin(0.5));
}

TEST_CASE("ComputeSubsolarPoint's declination is near zero at the equinoxes", "[gui][solar]") {
    CHECK(ComputeSubsolarPoint(/*dayOfYear=*/79, 12.0).latitudeDeg == Catch::Approx(0.0).margin(1.0));  // ~March 20
    CHECK(ComputeSubsolarPoint(/*dayOfYear=*/265, 12.0).latitudeDeg == Catch::Approx(0.0).margin(1.0)); // ~September 22
}

TEST_CASE("ComputeSubsolarPoint's longitude tracks UTC time at 15 degrees/hour", "[gui][solar]") {
    // Ignoring the small equation-of-time correction (at most a few
    // degrees), the subsolar longitude should be ~0 at UTC noon, and
    // shift 15 degrees east per hour earlier than noon / west per hour
    // later - this is the same real-world convention a sundial relies
    // on, not something specific to this implementation.
    CHECK(ComputeSubsolarPoint(100, 12.0).longitudeDeg == Catch::Approx(0.0).margin(5.0));
    CHECK(ComputeSubsolarPoint(100, 6.0).longitudeDeg == Catch::Approx(90.0).margin(5.0));
    CHECK(ComputeSubsolarPoint(100, 18.0).longitudeDeg == Catch::Approx(-90.0).margin(5.0));
}

TEST_CASE("ComputeSubsolarPoint's longitude stays within the valid -180..180 range", "[gui][solar]") {
    for (int hour = 0; hour <= 24; ++hour) {
        const auto point = ComputeSubsolarPoint(1, static_cast<double>(hour));
        CHECK(point.longitudeDeg > -180.0);
        CHECK(point.longitudeDeg <= 180.0);
    }
}
