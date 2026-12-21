#pragma once

#include <optional>

#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>

#include "solar_weather_parse.hpp"

// Real-time solar flux index / K-index poller (2026-10-03, user: "solar
// flux index, K-index, and the day/night terminator line" - the
// terminator shipped separately, this is the other half). Same plain
// QNetworkAccessManager GET-poll pattern as weather_client.hpp/.cpp,
// against NOAA Space Weather Prediction Center's own real public JSON
// endpoints - the exact field names/array shape of both were fetched and
// confirmed live before writing this class, not assumed from memory
// (see solar_weather_parse.cpp's own citations). The pure JSON parsing
// (ParseLatestKIndexKp/ParseLatestSfiFlux) lives in solar_weather_parse.
// hpp/.cpp instead of here, same "pure logic split out for testability"
// precedent as weather_forecast.hpp/weather_client.hpp's own split -
// this class needs Qt6::Network, the parsers don't.
namespace hl2::gui {

struct SolarWeatherData {
    double solarFluxIndex = 0.0; // 10.7cm (2800 MHz) flux - real-time, "SFI" in ham radio's own usual shorthand
    double kIndex = 0.0;         // planetary Kp, most recent 3-hour reading
    int aIndex = 0;              // running planetary A-index
};

class SolarWeatherClient : public QObject {
    Q_OBJECT
public:
    explicit SolarWeatherClient(QObject* parent = nullptr);

    /// Fetches immediately, then re-fetches every 30 minutes - matches
    /// WeatherClient's own interval; SWPC's own data updates on its own
    /// schedule (K-index every 3 hours, SFI a few times a day), no point
    /// polling faster.
    void Start();

    [[nodiscard]] const std::optional<SolarWeatherData>& Last() const { return _last; }

signals:
    void Updated(hl2::gui::SolarWeatherData data);
    void FetchFailed(QString reason);

private:
    void FetchNow();
    // Both the K-index and SFI fetches are fired together each poll
    // cycle; each completion calls this, which only actually emits
    // Updated once both of this cycle's own values have arrived.
    void MaybeEmit();

    QNetworkAccessManager _manager;
    QTimer _pollTimer;
    std::optional<double> _pendingSfi;
    std::optional<double> _pendingKp;
    std::optional<int> _pendingA;
    std::optional<SolarWeatherData> _last;
};

} // namespace hl2::gui
