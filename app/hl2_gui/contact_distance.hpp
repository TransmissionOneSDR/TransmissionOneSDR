#pragma once

#include <optional>
#include <utility>

#include <QString>

namespace hl2::gui {

/// How far away a station is from the home location (Settings > Display), and which way to point the beam.
struct ContactDistance {
    double km = 0.0;
    double bearingDeg = 0.0;    // short path, degrees from true north
    bool approximate = false;   // from the country's centre, not a grid square
};

/// Latitude and longitude of the home location, or nothing when it is not set.
using HomePosition = std::optional<std::pair<double, double>>;
[[nodiscard]] HomePosition ReadHomeLocation();

/// From the grid square when there is a usable one, else the centre of the callsign's country. Nothing when the home
/// location is not set or the station cannot be placed. `band` only matters for the 11 m callsign lists.
/// Anyone working through a whole log reads `home` once and passes it in. GUI thread only.
[[nodiscard]] std::optional<ContactDistance> FindContactDistance(const QString& call, const QString& band, const QString& grid,
                                                                  const HomePosition& home = ReadHomeLocation());

/// For a table cell: "5,432 km / 3,375 mi", with "~" in front when approximate.
[[nodiscard]] QString ShortDistance(const ContactDistance& d);
/// For the entry form: "Distance: 5,432 km (3,375 mi), beam 287°".
[[nodiscard]] QString DistanceLine(const ContactDistance& d);

} // namespace hl2::gui
