#include "solar_weather_client.hpp"

#include <QNetworkReply>

namespace hl2::gui {

namespace {
constexpr int kPollIntervalMs = 30 * 60 * 1000; // 30 minutes - matches WeatherClient's own interval

// NOAA SWPC's own real public endpoints - fetched and confirmed live
// before writing this file (both response shapes verified, not assumed
// from memory, same "verify don't guess" standard this session's own
// WSPRnet/PSK Reporter uploaders were built to):
//
// Planetary K-index: a JSON array of objects, OLDEST first, each like
// {"time_tag":"2026-09-26T00:00:00","Kp":3.33,"a_running":18,
// "station_count":8} - the most recent reading is the LAST array
// element.
constexpr const char* kKIndexUrl = "https://services.swpc.noaa.gov/products/noaa-planetary-k-index.json";
// 10.7cm (2800 MHz) solar flux: a JSON array of objects, NEWEST first,
// each like {"time_tag":"2026-10-02T22:00:00","frequency":2800,
// "flux":92.0, ...} - the most recent reading is the FIRST array
// element (the reverse order from the K-index endpoint above - verified
// live, not assumed to match).
constexpr const char* kSfiUrl = "https://services.swpc.noaa.gov/json/f107_cm_flux.json";
} // namespace

SolarWeatherClient::SolarWeatherClient(QObject* parent) : QObject(parent) {
    connect(&_pollTimer, &QTimer::timeout, this, &SolarWeatherClient::FetchNow);
}

void SolarWeatherClient::Start() {
    FetchNow();
    _pollTimer.start(kPollIntervalMs);
}

void SolarWeatherClient::FetchNow() {
    _pendingSfi.reset();
    _pendingKp.reset();
    _pendingA.reset();

    QNetworkReply* kReply = _manager.get(QNetworkRequest(QUrl(kKIndexUrl)));
    connect(kReply, &QNetworkReply::finished, this, [this, kReply] {
        kReply->deleteLater();
        if (kReply->error() != QNetworkReply::NoError) {
            emit FetchFailed(kReply->errorString());
            return;
        }
        std::optional<int> a;
        const auto kp = ParseLatestKIndexKp(kReply->readAll(), &a);
        if (!kp) {
            emit FetchFailed("Unexpected K-index response (missing Kp)");
            return;
        }
        _pendingKp = kp;
        _pendingA = a.value_or(0);
        MaybeEmit();
    });

    QNetworkReply* sfiReply = _manager.get(QNetworkRequest(QUrl(kSfiUrl)));
    connect(sfiReply, &QNetworkReply::finished, this, [this, sfiReply] {
        sfiReply->deleteLater();
        if (sfiReply->error() != QNetworkReply::NoError) {
            emit FetchFailed(sfiReply->errorString());
            return;
        }
        const auto flux = ParseLatestSfiFlux(sfiReply->readAll());
        if (!flux) {
            emit FetchFailed("Unexpected solar flux response (missing flux)");
            return;
        }
        _pendingSfi = flux;
        MaybeEmit();
    });
}

void SolarWeatherClient::MaybeEmit() {
    if (!_pendingSfi || !_pendingKp || !_pendingA) return; // still waiting on the other fetch
    SolarWeatherData data;
    data.solarFluxIndex = *_pendingSfi;
    data.kIndex = *_pendingKp;
    data.aIndex = *_pendingA;
    _last = data;
    emit Updated(data);
}

} // namespace hl2::gui
