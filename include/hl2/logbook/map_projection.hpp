#pragma once

#include <utility>
#include <vector>

// Maps Phase 1 (2026-08-14) - equirectangular lon/lat -> pixel projection,
// extracted as its own pure function (rather than left inline in
// CoverageMapWidget::paintEvent) so it's independently unit testable, same
// "pure math lib function, zero Qt dependency" tier as HaversineKm in this
// same directory's geo_math.hpp. Standard equirectangular formula:
//   x = (lon + 180) / 360 * width
//   y = (90 - lat) / 180 * height
// i.e. lon -180..+180 maps left-to-right across the full width, lat
// +90..-90 maps top-to-bottom across the full height (matches every other
// screen-space map widget's own top-left-origin convention).
namespace hl2::logbook {

/// Projects a (lon, lat) decimal-degree pair onto a `width` x `height`
/// pixel canvas using a plain equirectangular projection. Returns
/// {x, y} as doubles (callers needing an integer pixel round themselves -
/// this function stays a pure, precision-preserving projection).
[[nodiscard]] std::pair<double, double> LonLatToPixel(double lon, double lat, int width, int height);

/// Wraps a longitude into (-180, 180], preferring +180 over -180 at the
/// exact antimeridian so it stays this projection's own right edge (the
/// plain "((lon+180)%360+360)%360-180" trick collapses +180 down to -180,
/// which is mathematically the same point but the wrong pixel edge for a
/// flat, non-cyclic equirectangular render).
[[nodiscard]] double NormalizeLon(double lon);

/// A world-outline polygon (or any other multi-point shape) whose real
/// points straddle the antimeridian - e.g. a Russia/Alaska coastline
/// crossing +/-180 - corrupts if each point is wrapped into (-180, 180]
/// independently via NormalizeLon: two adjacent points a couple of
/// degrees apart in reality (like 179 and -179) land on opposite edges of
/// the canvas instead of staying next to each other, stretching the
/// polygon's fill across the whole visible width. Fixed here (found in
/// real use) by unwrapping the shape's longitude sequence ONCE as a
/// continuous (non-wrapping) run, each step the shortest-path delta from
/// the previous point, then shifts the whole run by a multiple of 360 so
/// it lands within (-180, 180] of `centerLon` (0.0 for this app's own
/// fixed, unzoomed Coverage map). Callers then project every point with
/// LonLatToPixel directly - no further per-point wrapping needed, since
/// LonLatToPixel already applies no wrap of its own (a lon far outside
/// +/-180 as a result of this unwrap just lands proportionally off-canvas,
/// which Qt's own painter clips like any other off-screen geometry).
[[nodiscard]] std::vector<double> UnwrapPolygonLongitudes(const std::vector<double>& lons, double centerLon = 0.0);

/// Zoom/pan-aware sibling of LonLatToPixel, 2026-08-28 (user: "have a zoom
/// function added to the maps please") - CoverageMapWidget's Coverage tab
/// was the last map view still hardcoded to a fixed, unzoomed world
/// projection (Globe already has zoom via its own orbit-camera distance).
/// `zoom` >= 1.0 shrinks the visible lon/lat span around (centerLon,
/// centerLat) proportionally (zoom=1 span is the full +/-180/+/-90 world,
/// matching LonLatToPixel's own fixed formula exactly at those defaults -
/// intentional, so existing callers/tests of the zoom=1 case stay valid
/// under either function). `lon` is wrapped to the shortest-path delta
/// from centerLon first (NormalizeLon), same as every other single-point
/// marker projection in this app - callers projecting a polygon that must
/// stay a continuous run (coastlines) should pre-unwrap via
/// UnwrapPolygonLongitudes(lons, centerLon) and call
/// ToPixelZoomedUnwrapped instead, which skips this function's own
/// per-point wrap.
[[nodiscard]] std::pair<double, double> ToPixelZoomed(
    double lon, double lat, int width, int height, double centerLon, double centerLat, double zoom);

/// Same formula as ToPixelZoomed but without the per-point NormalizeLon
/// wrap - for polygon point sequences already run through
/// UnwrapPolygonLongitudes(lons, centerLon), where re-wrapping each point
/// independently would re-introduce the exact antimeridian split that
/// function exists to avoid.
[[nodiscard]] std::pair<double, double> ToPixelZoomedUnwrapped(
    double lon, double lat, int width, int height, double centerLon, double centerLat, double zoom);

} // namespace hl2::logbook
