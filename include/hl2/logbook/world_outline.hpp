#pragma once

#include <vector>

// Real coastline outline data - land polygons from Natural Earth (public
// domain) via the world-atlas npm package (ISC license,
// unpkg.com/world-atlas@2/land-50m.json). Decoded from TopoJSON
// and simplified (0.45 deg distance-based decimation, arcs below 3 points
// after decimation dropped as sub-pixel noise at this map's small
// on-screen size) - to regenerate this data (fetch land-50m.json or
// the coarser land-110m.json from unpkg.com/world-atlas@2/, decode via a
// small TopoJSON decoder, simplify, re-emit).
namespace hl2::logbook {

struct LatLon {
    double lat = 0.0;
    double lon = 0.0;
};

using Polygon = std::vector<LatLon>;

/// One entry per land mass/island outer ring (holes/lakes are not
/// represented - same simplification the source data already applied).
/// Each polygon's own longitude sequence may need
/// UnwrapPolygonLongitudes() applied before projecting with
/// LonLatToPixel() - several of these (Russia/Alaska, Antarctica, Fiji)
/// straddle the antimeridian.
[[nodiscard]] const std::vector<Polygon>& WorldOutlinePolygons();

} // namespace hl2::logbook
