#include "shortwave_schedule.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QTimeZone>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <map>

namespace {

constexpr const char* kScheduleBaseUrl = "http://www.eibispace.de/dx/";

/// The schedule files to try, newest first: this season's, then the previous season's. EiBi publishes a new season's file some days
/// after the clock change, and the previous one is still a good guide until then.
QStringList CandidateFileNames() {
    const QDate today = QDateTime::currentDateTimeUtc().date();
    const QDate earlier = today.addDays(-200);
    QStringList names;
    names << QString::fromStdString(hl2::swl::EibiSeasonFileName(today.year(), today.month(), today.day()));
    names << QString::fromStdString(hl2::swl::EibiSeasonFileName(earlier.year(), earlier.month(), earlier.day()));
    names.removeDuplicates();
    return names;
}

QString ScheduleFolder() { return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/swl/"; }

} // namespace

ShortwaveSchedule::ShortwaveSchedule(QObject* parent) : QObject(parent), _network(new QNetworkAccessManager(this)) {}

QString ShortwaveSchedule::ScheduleFilePath() const { return ScheduleFolder() + CandidateFileNames().first(); }

bool ShortwaveSchedule::LoadFromDisk() {
    for (const QString& name : CandidateFileNames()) {
        QFile file(ScheduleFolder() + name);
        if (!file.open(QIODevice::ReadOnly)) continue;
        const QByteArray bytes = file.readAll();
        auto parsed = hl2::swl::ParseEibiCsv(std::string_view(bytes.constData(), static_cast<size_t>(bytes.size())));
        if (parsed.empty()) continue;
        _entries = std::move(parsed);
        _loadedFile = name;
        return true;
    }
    return false;
}

bool ShortwaveSchedule::NeedsDownload() const {
    if (_entries.empty() || _loadedFile.isEmpty()) return true;
    // Older than two weeks, or only the previous season's copy so far (the new one may have been published since).
    const QFileInfo info(ScheduleFolder() + _loadedFile);
    return !info.exists() || info.lastModified().daysTo(QDateTime::currentDateTime()) >= 14 ||
           _loadedFile != CandidateFileNames().first();
}

void ShortwaveSchedule::Download() {
    if (_reply) return;
    TryDownload(0);
}

void ShortwaveSchedule::TryDownload(int candidate) {
    const QStringList names = CandidateFileNames();
    if (candidate >= names.size()) {
        emit StatusChanged("The shortwave schedule could not be downloaded (eibispace.de has no schedule file for this season yet).");
        return;
    }
    const QString name = names[candidate];
    emit StatusChanged("Downloading the shortwave schedule (" + name + ")...");
    QNetworkRequest request{QUrl(QString::fromLatin1(kScheduleBaseUrl) + name)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    _reply = _network->get(request);
    connect(_reply, &QNetworkReply::finished, this, [this, candidate, name] {
        QNetworkReply* reply = _reply;
        _reply = nullptr;
        reply->deleteLater();
        const QByteArray bytes = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        // Check it parses before it replaces a good copy (a web error page would parse to nothing).
        const auto parsed = hl2::swl::ParseEibiCsv(std::string_view(bytes.constData(), static_cast<size_t>(bytes.size())));
        if (reply->error() != QNetworkReply::NoError || parsed.size() < 100) {
            TryDownload(candidate + 1); // this season's file is not published yet: fall back to the previous season's
            return;
        }
        QDir().mkpath(ScheduleFolder());
        QFile file(ScheduleFolder() + name);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) file.write(bytes);
        _entries = parsed;
        _loadedFile = name;
        emit StatusChanged(QString("Shortwave schedule loaded from %1: %2 broadcasts.").arg(name).arg(_entries.size()));
        emit ScheduleReady();
    });
}

std::vector<hl2::gui::SpectrumSpot> ShortwaveSchedule::OnAirNear(const std::vector<double>& centresKhz, double halfSpanKhz) const {
    std::vector<hl2::gui::SpectrumSpot> out;
    _lastLabelFreqsHz.clear();
    if (_entries.empty()) return out;
    const QDateTime utc = QDateTime::currentDateTimeUtc();
    const QDate date = utc.date();
    const int weekday = date.dayOfWeek() - 1; // Qt: Monday = 1
    const int minute = utc.time().hour() * 60 + utc.time().minute();

    // One label per frequency: several lines can share a frequency (different languages or targets in the same hour).
    std::map<long long, QString> byFreq;
    for (const auto& e : _entries) {
        const bool near = std::any_of(centresKhz.begin(), centresKhz.end(), [&](double c) { return std::abs(e.khz - c) <= halfSpanKhz; });
        if (!near) continue;
        if (!hl2::swl::IsOnAir(e, weekday, date.month(), date.day(), minute)) continue;
        const long long key = std::llround(e.khz * 1000.0);
        if (byFreq.count(key)) continue;
        QString station = QString::fromStdString(e.station);
        if (station.size() > 18) station = station.left(17) + QStringLiteral("…");
        QString label = station;
        if (!e.language.empty()) label += " (" + QString::fromStdString(hl2::swl::LanguageName(e.language)) + ")";
        byFreq[key] = label;
    }
    out.reserve(byFreq.size());
    for (const auto& [key, label] : byFreq) {
        hl2::gui::SpectrumSpot spot;
        spot.freqHz = static_cast<double>(key); // key is kHz * 1000 = Hz
        spot.label = label;
        out.push_back(spot);
        _lastLabelFreqsHz.push_back(spot.freqHz);
    }
    return out;
}

bool ShortwaveSchedule::IsShortwaveLabelFrequency(double freqHz) const {
    return std::find(_lastLabelFreqsHz.begin(), _lastLabelFreqsHz.end(), freqHz) != _lastLabelFreqsHz.end();
}
