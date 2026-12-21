#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>

#include "weather_forecast.hpp"

// Weather poller - polls on a fixed interval regardless of any UI reload.
// Reads the home location from the SAME `stats/homeLat`/`stats/homeLon`
// settings StatsWindow/CoverageMapWidget/Globe3dWidget already use (set by the
// operator in Settings > Display > Location and Chat > Home location; nothing is pre-filled) - one
// station location for the whole app instead of a second, independently
// configured one.
namespace hl2::gui {

class WeatherClient : public QObject {
    Q_OBJECT
public:
    explicit WeatherClient(QObject* parent = nullptr);

    /// Fetches immediately, then re-fetches every 30 minutes (Open-Meteo's
    /// own forecast only updates a few times/hour upstream, no point
    /// polling faster).
    void Start();

    [[nodiscard]] const std::optional<WeatherData>& Last() const { return _last; }

signals:
    void Updated(hl2::gui::WeatherData data);
    void FetchFailed(QString reason);

private:
    void FetchNow();

    QNetworkAccessManager _manager;
    QTimer _pollTimer;
    std::optional<WeatherData> _last;
};

} // namespace hl2::gui
