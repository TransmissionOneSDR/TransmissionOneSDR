#include "band_conditions_service.hpp"

#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>

namespace hl2::gui {

namespace {
constexpr const char* kFeedUrl = "https://www.hamqsl.com/solarxml.php";
constexpr qint64 kAutoRefetchSeconds = 60 * 60;
constexpr qint64 kForcedRefetchSeconds = 5 * 60;
} // namespace

BandConditionsService& BandConditionsService::Instance() {
    static BandConditionsService* instance = new BandConditionsService();   // lives for the whole program (parented to the application)
    return *instance;
}

BandConditionsService::BandConditionsService() : QObject(QCoreApplication::instance()), _network(new QNetworkAccessManager(this)) {
    connect(_network, &QNetworkAccessManager::finished, this, &BandConditionsService::OnFinished);
}

void BandConditionsService::LoadSaved() {
    if (_loaded) return;
    _loaded = true;
    _data = LoadCachedSolarData(&_fetchedAt);
}

SolarData BandConditionsService::Data() {
    LoadSaved();
    return _data;
}

QDateTime BandConditionsService::FetchedAt() {
    LoadSaved();
    return _fetchedAt;
}

void BandConditionsService::FetchIfNeeded(bool force) {
    LoadSaved();
    if (_fetching) return;
    const qint64 age = _data.valid && _fetchedAt.isValid() ? _fetchedAt.secsTo(QDateTime::currentDateTime()) : -1;
    if (age >= 0 && age < (force ? kForcedRefetchSeconds : kAutoRefetchSeconds)) return;
    _fetching = true;
    QNetworkRequest request{QUrl(QString::fromLatin1(kFeedUrl))};
    request.setHeader(QNetworkRequest::UserAgentHeader, "TransmissionOneSDR/0.1 (band conditions)");
    request.setTransferTimeout(20000);
    _network->get(request);
}

void BandConditionsService::OnFinished(QNetworkReply* reply) {
    reply->deleteLater();
    _fetching = false;
    if (reply->error() != QNetworkReply::NoError) {
        emit Failed(_data.valid ? "Could not reach the band-conditions server; showing the last figures." : "Could not reach the band-conditions server.");
        return;
    }
    const QByteArray body = reply->readAll();
    const SolarData data = ParseSolarXml(body);
    if (!data.valid) {
        emit Failed("The band-conditions server's answer was not in the expected form.");
        return;
    }
    _data = data;
    _fetchedAt = QDateTime::currentDateTime();
    QSettings settings;
    settings.setValue("bandConditions/xml", body);
    settings.setValue("bandConditions/fetchedAt", _fetchedAt.toSecsSinceEpoch());
    emit Updated();
}

} // namespace hl2::gui
