#include "weather_client.hpp"

#include <QNetworkReply>
#include <QSettings>

namespace hl2::gui {
namespace {
constexpr int kPollIntervalMs = 30 * 60 * 1000; // 30 minutes
} // namespace

WeatherClient::WeatherClient(QObject* parent) : QObject(parent) {
    connect(&_pollTimer, &QTimer::timeout, this, &WeatherClient::FetchNow);
}

void WeatherClient::Start() {
    FetchNow();
    _pollTimer.start(kPollIntervalMs);
}

void WeatherClient::FetchNow() {
    QSettings settings;
    // No location is assumed: until the operator sets a home location (Settings > Display > Location and Chat) there is nothing to fetch.
    if (!settings.contains("stats/homeLat") || !settings.contains("stats/homeLon")) {
        emit FetchFailed("Home location not set (Settings > Display > Location and Chat > Home location)");
        return;
    }
    double lat = settings.value("stats/homeLat").toDouble();
    double lon = settings.value("stats/homeLon").toDouble();

    QNetworkReply* reply = _manager.get(QNetworkRequest(QUrl(BuildOpenMeteoUrl(lat, lon))));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit FetchFailed(reply->errorString());
            return;
        }
        auto parsed = ParseOpenMeteoResponse(reply->readAll());
        if (!parsed) {
            emit FetchFailed("Unexpected response (missing current/daily)");
            return;
        }
        _last = parsed;
        emit Updated(*parsed);
    });
}

} // namespace hl2::gui
