#include "hl2/logbook/map_projection.hpp"

#include <cmath>

namespace hl2::logbook {

std::pair<double, double> LonLatToPixel(double lon, double lat, int width, int height) {
    double x = (lon + 180.0) / 360.0 * static_cast<double>(width);
    double y = (90.0 - lat) / 180.0 * static_cast<double>(height);
    return {x, y};
}

double NormalizeLon(double lon) {
    double wrapped = std::fmod(lon, 360.0);
    if (wrapped > 180.0) wrapped -= 360.0;
    if (wrapped < -180.0) wrapped += 360.0;
    return wrapped;
}

std::vector<double> UnwrapPolygonLongitudes(const std::vector<double>& lons, double centerLon) {
    if (lons.empty()) return {};

    std::vector<double> unwrapped(lons.size());
    unwrapped[0] = lons[0];
    for (size_t i = 1; i < lons.size(); i++) {
        double shortDelta = NormalizeLon(lons[i] - lons[i - 1]);
        unwrapped[i] = unwrapped[i - 1] + shortDelta;
    }

    // Shift the whole continuous run by a multiple of 360 so its first
    // point sits within (-180, 180] of centerLon - i.e. wherever this
    // canvas's own view actually is, not wherever the raw source data
    // happened to start.
    double shift = NormalizeLon(unwrapped[0] - centerLon) - (unwrapped[0] - centerLon);
    for (double& v : unwrapped) v += shift;
    return unwrapped;
}

std::pair<double, double> ToPixelZoomedUnwrapped(
    double lon, double lat, int width, int height, double centerLon, double centerLat, double zoom) {
    double lonSpan = 360.0 / zoom;
    double latSpan = 180.0 / zoom;
    double x = static_cast<double>(width) / 2.0 + (lon - centerLon) / lonSpan * static_cast<double>(width);
    double y = static_cast<double>(height) / 2.0 - (lat - centerLat) / latSpan * static_cast<double>(height);
    return {x, y};
}

std::pair<double, double> ToPixelZoomed(
    double lon, double lat, int width, int height, double centerLon, double centerLat, double zoom) {
    return ToPixelZoomedUnwrapped(centerLon + NormalizeLon(lon - centerLon), lat, width, height, centerLon, centerLat, zoom);
}

} // namespace hl2::logbook
