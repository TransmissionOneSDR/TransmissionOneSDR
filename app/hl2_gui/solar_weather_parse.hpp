#pragma once

#include <optional>

#include <QByteArray>

// Pure, QtCore-only parsers for NOAA SWPC's own real JSON endpoints - split
// out from solar_weather_client.hpp/.cpp (which needs Qt6::Network for the
// QNetworkAccessManager poller) for direct unit testing without pulling in
// Qt6::Network, same "pure logic split out for testability" precedent as
// weather_forecast.hpp's own ParseOpenMeteoResponse.
namespace hl2::gui {

/// Parses NOAA SWPC's own real planetary K-index JSON response (an
/// array of objects, OLDEST first) - the most recent Kp reading is the
/// LAST array element. `outA`, if given, also receives that same
/// element's own "a_running" field.
[[nodiscard]] std::optional<double> ParseLatestKIndexKp(const QByteArray& json, std::optional<int>* outA = nullptr);

/// Parses NOAA SWPC's own real 10.7cm solar flux JSON response (an
/// array of objects, NEWEST first - the opposite order from the
/// K-index endpoint above, verified live rather than assumed to match).
/// The most recent flux reading is the FIRST array element.
[[nodiscard]] std::optional<double> ParseLatestSfiFlux(const QByteArray& json);

} // namespace hl2::gui
