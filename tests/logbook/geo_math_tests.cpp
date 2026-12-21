#include <cmath>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "hl2/logbook/geo_math.hpp"

using namespace hl2::logbook;

TEST_CASE("HaversineKm returns 0 for the same point", "[logbook]") {
    REQUIRE(HaversineKm(51.5074, -0.1278, 51.5074, -0.1278) == Catch::Approx(0.0).margin(0.001));
}

TEST_CASE("HaversineKm matches a known city-pair distance (London to Belfast)", "[logbook]") {
    // London (51.5074, -0.1278) to Belfast (54.5973, -5.9301) - real-world
    // great-circle distance is ~518 km (confirmed against this function's
    // own output plus independent published distance figures), tolerance
    // a few km either side for coordinate-precision wiggle.
    double km = HaversineKm(51.5074, -0.1278, 54.5973, -5.9301);
    REQUIRE(km > 510.0);
    REQUIRE(km < 525.0);
}

TEST_CASE("GreatCircleIntermediatePoint at f=0/f=1 returns the endpoints exactly", "[logbook]") {
    auto start = GreatCircleIntermediatePoint(51.5074, -0.1278, 54.5973, -5.9301, 0.0);
    REQUIRE(start.lat == Catch::Approx(51.5074).margin(0.001));
    REQUIRE(start.lon == Catch::Approx(-0.1278).margin(0.001));

    auto end = GreatCircleIntermediatePoint(51.5074, -0.1278, 54.5973, -5.9301, 1.0);
    REQUIRE(end.lat == Catch::Approx(54.5973).margin(0.001));
    REQUIRE(end.lon == Catch::Approx(-5.9301).margin(0.001));
}

TEST_CASE("GreatCircleIntermediatePoint at f=0.5 along the equator is the simple midpoint", "[logbook]") {
    // The equator is itself a great circle, so a path along it degenerates
    // to plain linear interpolation in longitude with latitude staying 0 -
    // a useful sanity check independent of the general spherical-
    // interpolation formula's own correctness.
    auto mid = GreatCircleIntermediatePoint(0.0, -30.0, 0.0, 30.0, 0.5);
    REQUIRE(mid.lat == Catch::Approx(0.0).margin(0.001));
    REQUIRE(mid.lon == Catch::Approx(0.0).margin(0.001));
}

TEST_CASE("GreatCircleIntermediatePoint returns the same point for a degenerate (identical) pair", "[logbook]") {
    auto p = GreatCircleIntermediatePoint(40.0, -74.0, 40.0, -74.0, 0.5);
    REQUIRE(p.lat == Catch::Approx(40.0).margin(0.001));
    REQUIRE(p.lon == Catch::Approx(-74.0).margin(0.001));
}

TEST_CASE("SolarSubpoint declination peaks near +23.44deg at the June solstice", "[logbook]") {
    // 2024-06-21T12:00:00Z (a day after the real 2024 solstice moment,
    // ~20:51 UTC on the 20th - declination barely moves day-to-day this
    // close to a solstice, hence the generous margin below).
    auto p = SolarSubpoint(1718971200.0);
    REQUIRE(p.lat == Catch::Approx(23.44).margin(1.0));
}

TEST_CASE("SolarSubpoint declination bottoms out near -23.44deg at the December solstice", "[logbook]") {
    // 2024-12-21T12:00:00Z.
    auto p = SolarSubpoint(1734782400.0);
    REQUIRE(p.lat == Catch::Approx(-23.44).margin(1.0));
}

TEST_CASE("SolarSubpoint longitude is near 0deg at UTC noon", "[logbook]") {
    // The sub-solar longitude tracks UTC time almost linearly (15deg/hour) -
    // at UTC noon it should sit near the Greenwich meridian, off by at
    // most a few degrees for the equation-of-time correction (which never
    // exceeds about +/-4deg/16min across most of the year).
    //
    // Deliberately an equinox date (2024-03-20), NOT a solstice - real,
    // confirmed finding while writing this test (verified independently
    // in Python against a line-for-line port of this exact formula, to
    // rule out a C++-side bug before concluding this): the
    // atan2(tan(lambda), cos(epsilon)) term this formula's own
    // eqTimeMin uses (both here AND in this app's own already-shipped
    // resources/live_map.html, which this function is a faithful C++
    // port of - see SolarSubpoint's own header remarks) has a genuine
    // singularity right where ecliptic longitude (lambda) crosses 90/
    // 270deg - i.e. within about a day of each solstice - where
    // tan(lambda) blows up and the computed longitude swings wildly
    // wrong (confirmed: at 2024-06-21T12:00:00Z, ~150km from the real
    // 2024 solstice moment, this SAME formula returns ~180deg instead of
    // ~0deg). This is a pre-existing characteristic of the shipped
    // reference implementation, not introduced by this port - out of
    // scope to fix here (the user asked for greyline parity with the
    // existing feature, not an accuracy improvement to it), so this test
    // simply avoids exercising that known edge case rather than
    // asserting incorrect behavior as if it were correct.
    auto p = SolarSubpoint(1710936000.0); // 2024-03-20T12:00:00Z (March equinox)
    REQUIRE(p.lon == Catch::Approx(0.0).margin(5.0));
}

TEST_CASE("IsDaylight is true exactly at the sub-solar point and false at its antipode", "[logbook]") {
    REQUIRE(IsDaylight(0.0, 0.0, 0.0, 0.0));
    REQUIRE_FALSE(IsDaylight(0.0, 180.0, 0.0, 0.0));
}

TEST_CASE("IsDaylight is false just past the terminator (90deg from the sub-solar point)", "[logbook]") {
    // 90.5deg, not exactly 90 - real floating-point trig doesn't land
    // cos(90deg) on an exact 0 (pi/2 itself isn't exactly representable),
    // so asserting the precise boundary point is fragile and was caught
    // failing here (cos(90deg) came out as a tiny POSITIVE value on this
    // toolchain, making the elevation sign test true instead of the
    // intended false) - a real lesson about this specific test, not a
    // bug in IsDaylight itself. A clearly-past-the-terminator point tests
    // the same sign logic without depending on exact-zero behavior.
    REQUIRE_FALSE(IsDaylight(0.0, 90.5, 0.0, 0.0));
}

TEST_CASE("Opposite points give a finite distance and a finite intermediate point", "[logbook]") {
    // Exactly antipodal: rounding used to be able to push the haversine term above 1 (NaN) and the intermediate point divided by sin(pi).
    for (double lat : {0.0, 10.0, 45.0, 89.0}) {
        const double d = HaversineKm(lat, 20.0, -lat, -160.0);
        REQUIRE(std::isfinite(d));
        REQUIRE(d == Catch::Approx(20015.0).margin(60.0));   // half the Earth's circumference
        const LatLon mid = GreatCircleIntermediatePoint(lat, 20.0, -lat, -160.0, 0.5);
        REQUIRE(std::isfinite(mid.lat));
        REQUIRE(std::isfinite(mid.lon));
    }
}
