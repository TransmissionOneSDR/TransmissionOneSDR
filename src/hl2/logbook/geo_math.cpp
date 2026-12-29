#include "hl2/logbook/geo_math.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::logbook {

double HaversineKm(double lat1, double lon1, double lat2, double lon2) {
    constexpr double kEarthRadiusKm = 6371.0;
    // std::numbers::pi (C++23, <numbers>) instead of the plain
    // M_PI - MSVC doesn't define M_PI in <cmath> without the
    // _USE_MATH_DEFINES macro, and this project is already C++23 so the
    // standard-library constant is the more idiomatic choice here. Same
    // value, same formula, just a portable spelling.
    constexpr double kRad = std::numbers::pi / 180.0;
    double dLat = (lat2 - lat1) * kRad;
    double dLon = (lon2 - lon1) * kRad;
    double a = std::pow(std::sin(dLat / 2), 2) + std::cos(lat1 * kRad) * std::cos(lat2 * kRad) * std::pow(std::sin(dLon / 2), 2);
    a = std::clamp(a, 0.0, 1.0);   // rounding can leave a hair above 1 for opposite points, and sqrt(1 - a) would be NaN
    return kEarthRadiusKm * 2 * std::atan2(std::sqrt(a), std::sqrt(1 - a));
}

double InitialBearingDeg(double lat1, double lon1, double lat2, double lon2) {
    constexpr double kRad = std::numbers::pi / 180.0;
    const double phi1 = lat1 * kRad, phi2 = lat2 * kRad, dLambda = (lon2 - lon1) * kRad;
    const double y = std::sin(dLambda) * std::cos(phi2);
    const double x = std::cos(phi1) * std::sin(phi2) - std::sin(phi1) * std::cos(phi2) * std::cos(dLambda);
    double degrees = std::atan2(y, x) / kRad;
    if (degrees < 0.0) degrees += 360.0;
    return degrees;
}

LatLon GreatCircleIntermediatePoint(double lat1, double lon1, double lat2, double lon2, double f) {
    constexpr double kRad = std::numbers::pi / 180.0;
    constexpr double kDeg = 180.0 / std::numbers::pi;
    double phi1 = lat1 * kRad, lambda1 = lon1 * kRad;
    double phi2 = lat2 * kRad, lambda2 = lon2 * kRad;

    // Angular distance in radians - same haversine formula as HaversineKm,
    // just left as an angle (radians) instead of multiplied out to km.
    double dPhi = phi2 - phi1;
    double dLambda = lambda2 - lambda1;
    double a = std::pow(std::sin(dPhi / 2), 2) + std::cos(phi1) * std::cos(phi2) * std::pow(std::sin(dLambda / 2), 2);
    a = std::clamp(a, 0.0, 1.0);
    double delta = 2 * std::atan2(std::sqrt(a), std::sqrt(1 - a));

    if (delta < 1e-12) return {lat1, lon1}; // degenerate - same point, angular distance ~0

    double sinDelta = std::sin(delta);
    if (sinDelta < 1e-9) return {lat1, lon1}; // exactly opposite points: every great circle fits, and dividing by ~0 would blow up
    double A = std::sin((1.0 - f) * delta) / sinDelta;
    double B = std::sin(f * delta) / sinDelta;
    double x = A * std::cos(phi1) * std::cos(lambda1) + B * std::cos(phi2) * std::cos(lambda2);
    double y = A * std::cos(phi1) * std::sin(lambda1) + B * std::cos(phi2) * std::sin(lambda2);
    double z = A * std::sin(phi1) + B * std::sin(phi2);
    double phiI = std::atan2(z, std::sqrt(x * x + y * y));
    double lambdaI = std::atan2(y, x);
    return {phiI * kDeg, lambdaI * kDeg};
}

LatLon SolarSubpoint(double unixTimeSecs) {
    constexpr double kRad = std::numbers::pi / 180.0;
    constexpr double kDeg = 180.0 / std::numbers::pi;
    constexpr double kDaySecs = 86400.0;

    // Verbatim port of live_map.html's own _solarSubpoint (JS) - see this
    // function's own header remarks for why the two are kept in sync
    // rather than one calling the other (different languages, no shared
    // runtime).
    double jd = unixTimeSecs / kDaySecs + 2440587.5;
    double n = jd - 2451545.0;
    double L = std::fmod(280.460 + 0.9856474 * n, 360.0);
    if (L < 0.0) L += 360.0;
    double gDeg = std::fmod(357.528 + 0.9856003 * n, 360.0);
    if (gDeg < 0.0) gDeg += 360.0;
    double g = gDeg * kRad;
    double lambda = (L + 1.915 * std::sin(g) + 0.020 * std::sin(2 * g)) * kRad;
    double epsilon = 23.439 * kRad - 0.0000004 * n * kRad;
    double decl = std::asin(std::sin(epsilon) * std::sin(lambda));

    // UTC hour-of-day, 0-24 - fmod against the real Unix epoch (itself
    // UTC-aligned to a midnight) rather than needing a calendar
    // breakdown, unlike the JS original which reads it off a real Date
    // object's own getUTCHours()/Minutes()/Seconds().
    double secsSinceMidnight = std::fmod(unixTimeSecs, kDaySecs);
    if (secsSinceMidnight < 0.0) secsSinceMidnight += kDaySecs;
    double utcHours = secsSinceMidnight / 3600.0;

    double eqTimeMin = 4.0 * (L - 0.0057183 - (std::atan2(std::tan(lambda), std::cos(epsilon)) * kDeg));
    double lon = -15.0 * (utcHours - 12.0 + eqTimeMin / 60.0);
    double lonWrapped = std::fmod(lon + 540.0, 360.0) - 180.0;
    return {decl * kDeg, lonWrapped};
}

bool IsDaylight(double lat, double lon, double subLat, double subLon) {
    constexpr double kRad = std::numbers::pi / 180.0;
    // Solar elevation angle's own sign, via the standard formula
    // (identical structure to HaversineKm's own great-circle-angle
    // cosine term above) - sin(elevation) = sin(lat)*sin(subLat) +
    // cos(lat)*cos(subLat)*cos(lon-subLon); positive means the sun is
    // above this point's own horizon.
    double sinElevation = std::sin(lat * kRad) * std::sin(subLat * kRad) +
                           std::cos(lat * kRad) * std::cos(subLat * kRad) * std::cos((lon - subLon) * kRad);
    return sinElevation > 0.0;
}

} // namespace hl2::logbook
