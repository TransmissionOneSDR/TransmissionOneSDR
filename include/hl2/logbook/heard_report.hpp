#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// "Where am I heard" (2026-10-22): the reception reports other stations (or their automatic receivers) have made of
// this operator's signal, as PSK Reporter publishes them. Pure parsing and small helpers, no Qt and no network, so
// the window that shows them stays thin and these are unit-tested.
namespace hl2::logbook {

struct HeardReport {
    std::string receiverCall;
    std::string receiverLocator;     // Maidenhead, 4 or 6 characters, may be empty
    double frequencyHz = 0.0;
    std::string mode;                // "FT8", "FT4", "WSPR", "CW", ...
    std::optional<int> snrDb;
    long long timeUnix = 0;          // when the report was made (UTC seconds)
};

/// Parses the XML PSK Reporter's query API returns (<receptionReport .../> elements). Tolerant: elements without a
/// receiver callsign or frequency are skipped, unknown attributes ignored.
[[nodiscard]] std::vector<HeardReport> ParsePskReporterReports(std::string_view xml);

/// Centre of a Maidenhead square (4 or 6 characters, case-insensitive) as {lat, lon}, or nullopt if it is not valid.
[[nodiscard]] std::optional<std::pair<double, double>> MaidenheadCentre(std::string_view locator);

/// "20m" style band name for a frequency in Hz (amateur HF/6m/2m bands), or "" when it is outside them.
[[nodiscard]] std::string HeardBandName(double frequencyHz);

}  // namespace hl2::logbook
