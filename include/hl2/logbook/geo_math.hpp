#pragma once

#include "hl2/logbook/world_outline.hpp" // LatLon - reused for GreatCircleIntermediatePoint's own return type, see that function's own remarks

// Stats Window Phase 1 (2026-08-14) - great-circle distance between two
// lat/lon points (standard haversine formula, EarthRadiusKm = 6371.0). Used by
// StatsWindow's own "Best DX" section (distance from the user's home
// QTH to each worked entity's approximate lat/lon, from DxccLookup::
// LookupLatLon). Pure math, zero dependency beyond <cmath>.
namespace hl2::logbook {

/// Great-circle distance between (lat1, lon1) and (lat2, lon2), in
/// kilometers. All arguments are decimal degrees.
[[nodiscard]] double HaversineKm(double lat1, double lon1, double lat2, double lon2);

/// Initial great-circle bearing from point 1 to point 2, in degrees clockwise from true north (0..360).
[[nodiscard]] double InitialBearingDeg(double lat1, double lon1, double lat2, double lon2);

/// One point (lat, lon, decimal degrees) along the great-circle path
/// between (lat1,lon1) and (lat2,lon2), at fraction `f` of the way there
/// (0.0 = the start point, 1.0 = the end point) - the standard spherical
/// interpolation ("slerp") formula (Ed Williams' Aviation Formulary,
/// widely used for exactly this "draw a curved path between two lat/lons
/// on a map" purpose). Added 2026-09-05 for CoverageMapWidget's own
/// animated great-circle tracking lines (user: "make the lines arc
/// naturally") - callers build a polyline by sampling several fractions
/// (see that widget's own remarks for how many/why) rather than this
/// function returning the whole path itself, so it stays a small,
/// independently testable piece of pure math like HaversineKm above.
/// Degenerate case (lat1,lon1) == (lat2,lon2): returns the same point for
/// every fraction (angular distance is 0, so the interpolation is
/// undefined otherwise - guarded explicitly rather than relying on
/// sin(0)/sin(0) happening to behave). Returns the existing LatLon
/// struct (world_outline.hpp) rather than declaring a second one -
/// same {lat, lon} shape this file's own callers (CoverageMapWidget)
/// already use for coastline polygons.
[[nodiscard]] LatLon GreatCircleIntermediatePoint(double lat1, double lon1, double lat2, double lon2, double f);

/// Sub-solar point (the lat/lon directly under the sun) at the given
/// moment - standard low-precision solar-position approximation (NOAA/
/// USNO formula, accurate to a fraction of a degree - plenty for a
/// visual day/night overlay). This is a straight C++ port of this app's
/// own resources/live_map.html's `_solarSubpoint` (verbatim math, same
/// formula, kept in sync between the two - see that file's own remarks),
/// added 2026-09-09 for CoverageMapWidget's own greyline feature (user:
/// "can we have a greyline for the coverage map"). unixTimeSecs is
/// seconds since 1970-01-01T00:00:00Z (UTC) - callers convert from
/// whatever real clock type they have (e.g. QDateTime::
/// currentSecsSinceEpoch()) rather than this file taking a Qt
/// dependency, same "pure math, zero dependency beyond <cmath>"
/// discipline as HaversineKm/GreatCircleIntermediatePoint above.
[[nodiscard]] LatLon SolarSubpoint(double unixTimeSecs);

/// True if (lat, lon) is on the daylight side of the terminator, given
/// the sub-solar point (subLat, subLon) from SolarSubpoint - the
/// standard solar-elevation-angle sign test (elevation > 0 = sun above
/// the horizon). CoverageMapWidget's greyline tests each screen pixel's
/// underlying lat/lon this way rather than tracing the day/night
/// terminator as a polygon outline, avoiding the antimeridian/pole-
/// wrapping edge cases a polygon-ring approach needs near the solstices.
[[nodiscard]] bool IsDaylight(double lat, double lon, double subLat, double subLon);

} // namespace hl2::logbook
