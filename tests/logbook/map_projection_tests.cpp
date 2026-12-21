#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "hl2/logbook/map_projection.hpp"

using namespace hl2::logbook;

TEST_CASE("LonLatToPixel maps (0,0) to the canvas center", "[logbook]") {
    auto [x, y] = LonLatToPixel(0.0, 0.0, 360, 180);
    REQUIRE(x == Catch::Approx(180.0));
    REQUIRE(y == Catch::Approx(90.0));
}

TEST_CASE("LonLatToPixel maps (-180,90) to the top-left corner", "[logbook]") {
    auto [x, y] = LonLatToPixel(-180.0, 90.0, 360, 180);
    REQUIRE(x == Catch::Approx(0.0));
    REQUIRE(y == Catch::Approx(0.0));
}

TEST_CASE("LonLatToPixel maps (180,-90) to the bottom-right corner", "[logbook]") {
    auto [x, y] = LonLatToPixel(180.0, -90.0, 360, 180);
    REQUIRE(x == Catch::Approx(360.0));
    REQUIRE(y == Catch::Approx(180.0));
}

TEST_CASE("LonLatToPixel scales with a non-square canvas", "[logbook]") {
    // Belfast-ish coordinates (54.72 N, -6.19 W) on an 800x400 canvas -
    // sanity-checks the general formula beyond the three corner/center
    // cases above.
    auto [x, y] = LonLatToPixel(-0.127758, 51.507351, 800, 400);
    REQUIRE(x == Catch::Approx((-0.127758 + 180.0) / 360.0 * 800.0));
    REQUIRE(y == Catch::Approx((90.0 - 51.507351) / 180.0 * 400.0));
}

// NormalizeLon/UnwrapPolygonLongitudes guard a REAL antimeridian
// corruption bug seen in use ("the map graphics get corrupted"). See map_projection.hpp's own remarks on both functions.

TEST_CASE("NormalizeLon preserves exact boundaries and wraps out-of-range values", "[logbook]") {
    REQUIRE(NormalizeLon(180.0) == Catch::Approx(180.0));
    REQUIRE(NormalizeLon(-180.0) == Catch::Approx(-180.0));
    REQUIRE(NormalizeLon(179.0) == Catch::Approx(179.0));
    REQUIRE(NormalizeLon(-179.0) == Catch::Approx(-179.0));
    REQUIRE(NormalizeLon(181.0) == Catch::Approx(-179.0));
    REQUIRE(NormalizeLon(-181.0) == Catch::Approx(179.0));
    REQUIRE(NormalizeLon(540.0) == Catch::Approx(180.0));
    REQUIRE(NormalizeLon(-540.0) == Catch::Approx(-180.0));
}

TEST_CASE("UnwrapPolygonLongitudes keeps consecutive points close across the antimeridian", "[logbook]") {
    // 179 and -179 are 2 degrees apart the short way - the unwrapped
    // sequence must reflect that (179, 181), not jump to (179, -179).
    auto unwrapped = UnwrapPolygonLongitudes({179.0, -179.0}, 0.0);
    REQUIRE(unwrapped[1] - unwrapped[0] == Catch::Approx(2.0));
}

TEST_CASE("UnwrapPolygonLongitudes changes nothing for a non-crossing polygon", "[logbook]") {
    std::vector<double> input = {10.0, 15.0, 20.0, 12.0};
    auto unwrapped = UnwrapPolygonLongitudes(input, 0.0);
    REQUIRE(unwrapped == input);
}

TEST_CASE("UnwrapPolygonLongitudes shifts the sequence to land near the given centerLon", "[logbook]") {
    auto unwrapped = UnwrapPolygonLongitudes({179.0, -179.0}, 170.0);
    REQUIRE(unwrapped[0] >= 170.0 - 180.0);
    REQUIRE(unwrapped[0] <= 170.0 + 180.0);
    REQUIRE(unwrapped[1] - unwrapped[0] == Catch::Approx(2.0));
}

TEST_CASE("Unwrapped antimeridian-crossing polygon projects as a continuous shape, not a corrupted stretch", "[logbook]") {
    const int width = 720, height = 360;

    auto unwrapped = UnwrapPolygonLongitudes({179.0, -179.0}, 0.0);
    auto [fixedX1, fixedY1] = LonLatToPixel(unwrapped[0], 0.0, width, height);
    auto [fixedX2, fixedY2] = LonLatToPixel(unwrapped[1], 0.0, width, height);
    (void)fixedY1;
    (void)fixedY2;
    REQUIRE(std::abs(fixedX2 - fixedX1) < width * 0.1);

    // Confirms the old per-point-wrap approach really did stretch across
    // most of the canvas - the regression this test guards against.
    auto [brokenX1, brokenY1] = LonLatToPixel(179.0, 0.0, width, height);
    auto [brokenX2, brokenY2] = LonLatToPixel(-179.0, 0.0, width, height);
    (void)brokenY1;
    (void)brokenY2;
    REQUIRE(std::abs(brokenX2 - brokenX1) > width * 0.5);
}

// ToPixelZoomed/ToPixelZoomedUnwrapped, 2026-08-28 (user: "have a zoom
// function added to the maps please") - CoverageMapWidget's own zoom/pan
// projection. zoom=1/center=(0,0) must match LonLatToPixel's own fixed
// formula exactly (that's the whole point of a shared default - a
// freshly-opened, never-zoomed map looks identical either way).

TEST_CASE("ToPixelZoomed at zoom=1 and center (0,0) matches LonLatToPixel exactly", "[logbook]") {
    for (auto [lon, lat] : std::vector<std::pair<double, double>>{{0.0, 0.0}, {-180.0, 90.0}, {180.0, -90.0}, {-6.19, 54.72}}) {
        auto [zx, zy] = ToPixelZoomed(lon, lat, 800, 400, 0.0, 0.0, 1.0);
        auto [fx, fy] = LonLatToPixel(lon, lat, 800, 400);
        REQUIRE(zx == Catch::Approx(fx));
        REQUIRE(zy == Catch::Approx(fy));
    }
}

TEST_CASE("ToPixelZoomed maps the center lon/lat to the canvas center at any zoom", "[logbook]") {
    auto [x, y] = ToPixelZoomed(30.0, 10.0, 800, 400, 30.0, 10.0, 4.0);
    REQUIRE(x == Catch::Approx(400.0));
    REQUIRE(y == Catch::Approx(200.0));
}

TEST_CASE("ToPixelZoomed halves the visible span each doubling of zoom", "[logbook]") {
    // A point 10 degrees of lon east of center should land twice as far
    // from the canvas center in pixels when zoom doubles (half the world
    // span visible -> same pixel width represents half the degrees).
    auto [x1, y1] = ToPixelZoomed(10.0, 0.0, 800, 400, 0.0, 0.0, 1.0);
    auto [x2, y2] = ToPixelZoomed(10.0, 0.0, 800, 400, 0.0, 0.0, 2.0);
    (void)y1;
    (void)y2;
    REQUIRE((x2 - 400.0) == Catch::Approx((x1 - 400.0) * 2.0));
}

TEST_CASE("ToPixelZoomed wraps a far-side lon to its shortest-path delta from centerLon", "[logbook]") {
    // centerLon=170, lon=-175: shortest path is +15 degrees (through the
    // antimeridian), not the naive -345 degree raw difference - same
    // NormalizeLon-based wrap every other single-point marker projection
    // in this app relies on.
    auto [x, y] = ToPixelZoomed(-175.0, 0.0, 720, 360, 170.0, 0.0, 1.0);
    (void)y;
    REQUIRE(x == Catch::Approx(360.0 + 15.0 / 360.0 * 720.0));
}

TEST_CASE("ToPixelZoomedUnwrapped applies no lon wrap, unlike ToPixelZoomed", "[logbook]") {
    auto [x, y] = ToPixelZoomedUnwrapped(200.0, 0.0, 720, 360, 0.0, 0.0, 1.0);
    (void)y;
    REQUIRE(x == Catch::Approx(360.0 + 200.0 / 360.0 * 720.0));
}
