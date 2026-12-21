#pragma once

// Subsolar point calculation (2026-10-03, user: "grayline/solar-weather
// overlay on the 3D Globe... the day/night terminator line") - pure,
// Qt-free astronomy math (no QDateTime dependency, so it's directly
// unit-testable against known reference points like the solstices),
// same "pure logic split out for testability" convention as
// band_conditions.hpp/ft_qso_tracker.hpp elsewhere in this directory.
//
// Standard, well-known approximations - NOT survey-grade precision, and
// not meant to be: a visual grayline overlay on a 3D globe only needs
// accuracy to within about a degree, which these give (Cooper's equation
// for declination is accurate to roughly +-1 degree; the equation-of-time
// approximation to roughly +-1 minute). Verified against known reference
// values (declination +-23.44 degrees at the solstices, ~0 at the
// equinoxes) in this module's own tests, not against any external
// ephemeris service.
namespace hl2::gui {

struct SubsolarPoint {
    double latitudeDeg = 0.0;  // equal to the sun's declination
    double longitudeDeg = 0.0; // where local apparent solar time is 12:00 noon right now
};

// `dayOfYear` is 1-366 (January 1st = 1); `utcHours` is the current UTC
// time of day as a fractional hour (0.0-24.0, e.g. 13.5 for 13:30 UTC).
[[nodiscard]] SubsolarPoint ComputeSubsolarPoint(int dayOfYear, double utcHours);

} // namespace hl2::gui
