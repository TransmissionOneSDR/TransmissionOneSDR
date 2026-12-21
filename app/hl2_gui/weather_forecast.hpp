#pragma once

#include <optional>
#include <vector>

#include <QByteArray>
#include <QString>

// Weather (Open-Meteo) - uses the free, no-API-key Open-Meteo endpoint,
// the WMO weather-code table, and whole-number rounding. Split into a pure QtCore-only parser
// (this file) plus a QNetworkAccessManager-owning poller
// (weather_client.hpp) specifically so the actual parsing logic is unit
// testable without a live network call or a QApplication event loop -
// same "pure function, dependency-light" split as spot_json.hpp's own
// remarks.
namespace hl2::gui {

/// One day of the Open-Meteo `daily` block.
struct ForecastDay {
    QString date;  // ISO "YYYY-MM-DD", as Open-Meteo returns it
    int hiC = 0;
    int loC = 0;
    QString desc;
};

/// Parsed result of a single Open-Meteo `/v1/forecast` response - holds
/// the fields the weather badge and popup display.
struct WeatherData {
    int tempC = 0;
    QString desc;
    int windKmh = 0;
    int humidity = 0;
    std::vector<ForecastDay> days;
};

/// Open-Meteo's WMO weather_code -> short human text, using the
/// documented WMO 4677 subset. Unknown codes return "-".
[[nodiscard]] QString WmoCodeToText(int code);

/// Parses a raw Open-Meteo `/v1/forecast?current=...&daily=...` JSON
/// response body. Returns std::nullopt if `json` isn't valid JSON or is
/// missing the `current`/`daily` blocks this app actually requests -
/// surfaced as an empty optional rather than an exception.
[[nodiscard]] std::optional<WeatherData> ParseOpenMeteoResponse(const QByteArray& json);

/// Builds the actual request URL for `latitude`/`longitude` - split out
/// as its own pure function so WeatherClient's URL construction is
/// verifiable without a real QNetworkAccessManager.
[[nodiscard]] QString BuildOpenMeteoUrl(double latitude, double longitude);

} // namespace hl2::gui
