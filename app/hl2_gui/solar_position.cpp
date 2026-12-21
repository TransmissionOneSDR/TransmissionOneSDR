#include "solar_position.hpp"

#include <cmath>
#include <numbers>

namespace hl2::gui {

namespace {
double DegToRad(double deg) { return deg * std::numbers::pi / 180.0; }
double RadToDeg(double rad) { return rad * 180.0 / std::numbers::pi; }
// Wraps to (-180, 180].
double WrapLongitude(double lon) {
    double wrapped = std::fmod(lon + 180.0, 360.0);
    if (wrapped <= 0.0) wrapped += 360.0;
    return wrapped - 180.0;
}
} // namespace

SubsolarPoint ComputeSubsolarPoint(int dayOfYear, double utcHours) {
    const double n = static_cast<double>(dayOfYear);

    // Solar declination - Cooper's equation, a standard, widely-cited
    // approximation (accurate to roughly +-1 degree): declination = sun's
    // own latitude. 284 shifts the sine's own zero-crossing to land near
    // the equinoxes (day ~81 and ~264) rather than day 0.
    const double declinationDeg = 23.45 * std::sin(DegToRad(360.0 * (284.0 + n) / 365.0));

    // Equation of time (minutes) - how far "solar noon" (the sun's own
    // highest point) drifts from clock noon over the year, from Earth's
    // orbital eccentricity and axial tilt. Standard approximation
    // (accurate to roughly +-1 minute); B is the same "days since
    // reference" angle Cooper's equation uses, in radians.
    const double b = DegToRad(360.0 * (n - 81.0) / 365.0);
    const double equationOfTimeMinutes = 9.87 * std::sin(2.0 * b) - 7.53 * std::cos(b) - 1.5 * std::sin(b);

    // The sun is directly overhead wherever local apparent solar time is
    // 12:00 noon right now - at UTC 12:00 (ignoring the equation of
    // time), that's longitude 0 degrees; each UTC hour earlier/later
    // shifts the subsolar longitude 15 degrees east/west (360 degrees /
    // 24 hours).
    const double apparentUtcHours = utcHours + equationOfTimeMinutes / 60.0;
    const double longitudeDeg = WrapLongitude(-15.0 * (apparentUtcHours - 12.0));

    return SubsolarPoint{declinationDeg, longitudeDeg};
}

} // namespace hl2::gui
