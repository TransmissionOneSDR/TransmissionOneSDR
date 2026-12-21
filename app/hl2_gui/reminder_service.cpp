#include "reminder_service.hpp"

#include <algorithm>
#include <chrono>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

namespace hl2::gui {

namespace {

constexpr const char* kContestFeed = "https://www.contestcalendar.com/calendar.rss";

QString CacheFile() { return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/reminders/contests.rss"; }

std::chrono::sys_seconds NowUtc() { return std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()); }

std::chrono::sys_seconds FromSecs(qint64 secs) { return std::chrono::sys_seconds{std::chrono::seconds{secs}}; }
qint64 ToSecs(std::chrono::sys_seconds t) { return static_cast<qint64>(t.time_since_epoch().count()); }

QString InText(int minutes) {
    if (minutes <= 0) return "now";
    return minutes == 1 ? "in 1 minute" : QString("in %1 minutes").arg(minutes);
}

} // namespace

ReminderService::ReminderService(ScheduleLookup schedule, QObject* parent) : QObject(parent), _schedule(std::move(schedule)) {
    QSettings settings;
    {
        const QJsonDocument doc = QJsonDocument::fromJson(settings.value("reminders/watches").toString().toUtf8());
        for (const QJsonValue& v : doc.array()) {
            const QJsonObject o = v.toObject();
            hl2::swl::SwlWatch w;
            w.text = o["text"].toString().toStdString();
            w.khz = o["khz"].toDouble();
            w.leadMinutes = std::clamp(o["lead"].toInt(5), 1, 120);
            w.receiver = o["rx"].toInt(1) == 2 ? 2 : 1;
            if (!w.text.empty()) _watches.push_back(std::move(w));
        }
    }
    {
        const QJsonDocument doc = QJsonDocument::fromJson(settings.value("reminders/own").toString().toUtf8());
        for (const QJsonValue& v : doc.array()) {
            const QJsonObject o = v.toObject();
            hl2::swl::CalendarEvent e;
            e.title = o["title"].toString().toStdString();
            e.category = o["category"].toString("Other").toStdString();
            e.start = FromSecs(static_cast<qint64>(o["start"].toDouble()));
            e.end = FromSecs(static_cast<qint64>(o["end"].toDouble()));
            e.repeatDays = std::clamp(o["repeat"].toInt(0), 0, 365);
            if (!e.title.empty() && e.end > e.start) _own.push_back(std::move(e));
        }
    }
    {
        const QJsonDocument doc = QJsonDocument::fromJson(settings.value("reminders/recordings").toString().toUtf8());
        for (const QJsonValue& v : doc.array()) {
            const QJsonObject o = v.toObject();
            hl2::swl::CalendarEvent e;
            e.title = o["title"].toString().toStdString();
            e.category = "Recording";
            e.start = FromSecs(static_cast<qint64>(o["start"].toDouble()));
            e.end = FromSecs(static_cast<qint64>(o["end"].toDouble()));
            e.repeatDays = std::clamp(o["repeat"].toInt(0), 0, 365);
            e.freqKhz = o["khz"].toDouble();
            e.receiver = o["rx"].toInt(1) == 2 ? 2 : 1;
            e.mode = o["mode"].toString().toStdString();
            if (!e.title.empty() && e.end > e.start) _recordings.push_back(std::move(e));
        }
    }
    _contestAlerts = settings.value("reminders/contestAlerts", false).toBool();
    _contestLead = std::clamp(settings.value("reminders/contestLead", 30).toInt(), 1, 1440);
    _ownLead = std::clamp(settings.value("reminders/ownLead", 15).toInt(), 1, 1440);

    LoadCachedContests();
    _network = new QNetworkAccessManager(this);
    _timer = new QTimer(this);
    _timer->setInterval(30 * 1000);
    connect(_timer, &QTimer::timeout, this, [this] { Tick(); });
    _timer->start();
    _recordTimer = new QTimer(this);
    _recordTimer->setInterval(5000);
    connect(_recordTimer, &QTimer::timeout, this, [this] { RecordingTick(); });
    _recordTimer->start();
    // Contest calendar: when the cache is old, and every 12 hours while the program runs.
    QTimer::singleShot(5000, this, [this] { RefreshContests(false); });
    auto* refresh = new QTimer(this);
    refresh->setInterval(12 * 3600 * 1000);
    connect(refresh, &QTimer::timeout, this, [this] { RefreshContests(false); });
    refresh->start();
}

void ReminderService::SaveWatches() const {
    QJsonArray array;
    for (const auto& w : _watches) {
        QJsonObject o;
        o["text"] = QString::fromStdString(w.text);
        o["khz"] = w.khz;
        o["lead"] = w.leadMinutes;
        o["rx"] = w.receiver;
        array.append(o);
    }
    QSettings().setValue("reminders/watches", QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact)));
}

void ReminderService::SaveOwn() const {
    QJsonArray array;
    for (const auto& e : _own) {
        QJsonObject o;
        o["title"] = QString::fromStdString(e.title);
        o["category"] = QString::fromStdString(e.category);
        o["start"] = static_cast<double>(ToSecs(e.start));
        o["end"] = static_cast<double>(ToSecs(e.end));
        o["repeat"] = e.repeatDays;
        array.append(o);
    }
    QSettings().setValue("reminders/own", QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact)));
}

void ReminderService::AddWatch(const hl2::swl::SwlWatch& watch) {
    _watches.push_back(watch);
    SaveWatches();
}

void ReminderService::RemoveWatch(size_t index) {
    if (index >= _watches.size()) return;
    _watches.erase(_watches.begin() + static_cast<std::ptrdiff_t>(index));
    SaveWatches();
}

bool ReminderService::IsWatched(const hl2::swl::EibiEntry& entry) const {
    return std::any_of(_watches.begin(), _watches.end(), [&](const hl2::swl::SwlWatch& w) { return hl2::swl::WatchMatches(entry, w); });
}

void ReminderService::RemoveWatchesFor(const hl2::swl::EibiEntry& entry) {
    const auto before = _watches.size();
    _watches.erase(std::remove_if(_watches.begin(), _watches.end(), [&](const hl2::swl::SwlWatch& w) { return hl2::swl::WatchMatches(entry, w); }), _watches.end());
    if (_watches.size() != before) SaveWatches();
}


void ReminderService::SaveRecordings() const {
    QJsonArray array;
    for (const auto& e : _recordings) {
        QJsonObject o;
        o["title"] = QString::fromStdString(e.title);
        o["start"] = static_cast<double>(ToSecs(e.start));
        o["end"] = static_cast<double>(ToSecs(e.end));
        o["repeat"] = e.repeatDays;
        o["khz"] = e.freqKhz;
        o["rx"] = e.receiver;
        o["mode"] = QString::fromStdString(e.mode);
        array.append(o);
    }
    QSettings().setValue("reminders/recordings", QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact)));
}

void ReminderService::AddRecording(const hl2::swl::CalendarEvent& event) {
    _recordings.push_back(event);
    SaveRecordings();
}

void ReminderService::ReplaceRecording(size_t index, const hl2::swl::CalendarEvent& event) {
    if (index >= _recordings.size()) return;
    _recordings[index] = event;
    SaveRecordings();
}

void ReminderService::RemoveRecording(size_t index) {
    if (index >= _recordings.size()) return;
    _recordings.erase(_recordings.begin() + static_cast<std::ptrdiff_t>(index));
    SaveRecordings();
}

void ReminderService::RecordingBegan(bool began) {
    if (!began) _activeRecordingKey.clear();   // it could not start: nothing to stop at the end (and it is not tried again for this slot)
}

// Every few seconds: starts the slot whose time has come, stops it at its end. A slot is started once; if the program is opened in the middle of
// one, it starts then and records the rest.
void ReminderService::RecordingTick() {
    const auto now = NowUtc();
    if (!_activeRecordingKey.empty()) {
        if (now >= _activeRecordingEnd) {
            _activeRecordingKey.clear();
            emit RecordingStop();
        }
        return;
    }
    for (const auto& r : _recordings) {
        hl2::swl::CalendarEvent next;
        if (!hl2::swl::NextOccurrence(r, now, next) || next.start > now || now >= next.end) continue;
        const std::string key = next.title + "|" + std::to_string(next.start.time_since_epoch().count());
        if (key == _lastStartedKey) continue;
        _lastStartedKey = key;
        _activeRecordingKey = key;
        _activeRecordingEnd = next.end;
        emit RecordingStart(next);
        return;
    }
}

void ReminderService::AddOwnEvent(const hl2::swl::CalendarEvent& event) {
    _own.push_back(event);
    SaveOwn();
}

void ReminderService::ReplaceOwnEvent(size_t index, const hl2::swl::CalendarEvent& event) {
    if (index >= _own.size()) return;
    _own[index] = event;
    SaveOwn();
}

void ReminderService::RemoveOwnEvent(size_t index) {
    if (index >= _own.size()) return;
    _own.erase(_own.begin() + static_cast<std::ptrdiff_t>(index));
    SaveOwn();
}

void ReminderService::SetContestAlerts(bool on) {
    _contestAlerts = on;
    QSettings().setValue("reminders/contestAlerts", on);
}

void ReminderService::SetContestLeadMinutes(int minutes) {
    _contestLead = std::clamp(minutes, 1, 1440);
    QSettings().setValue("reminders/contestLead", _contestLead);
}

void ReminderService::SetOwnLeadMinutes(int minutes) {
    _ownLead = std::clamp(minutes, 1, 1440);
    QSettings().setValue("reminders/ownLead", _ownLead);
}

bool ReminderService::FirstTimeFor(const std::string& key) {
    if (_fired.size() > 500) _fired.clear();   // a bound on what is remembered; an old reminder cannot come due again anyway
    return _fired.insert(key).second;
}

void ReminderService::Tick() {
    const auto now = NowUtc();
    if (!_watches.empty() && _schedule) {
        if (const auto* entries = _schedule(); entries && !entries->empty()) {
            for (const auto& due : hl2::swl::DueReminders(*entries, _watches, now)) {
                if (!FirstTimeFor("swl|" + due.key)) continue;
                const auto& e = (*entries)[due.entryIndex];
                QString text = QString("Shortwave %1: %2 %3 kHz").arg(InText(due.minutesUntil), QString::fromStdString(e.station), QString::number(e.khz, 'f', e.khz == static_cast<long long>(e.khz) ? 0 : 1));
                const QString language = QString::fromStdString(hl2::swl::LanguageName(e.language));
                if (!language.isEmpty()) text += " (" + language + ")";
                emit ReminderDue(text, e.khz, _watches[due.watchIndex].receiver);
            }
        }
    }
    for (const auto& due : hl2::swl::DueEvents(_own, now, _ownLead)) {
        if (!FirstTimeFor("own|" + due.key)) continue;
        emit ReminderDue(QString("%1 %2: %3").arg(QString::fromStdString(due.event.category), InText(due.minutesUntil), QString::fromStdString(due.event.title)), 0.0, 1);
    }
    if (_contestAlerts) {
        for (const auto& due : hl2::swl::DueEvents(_contests, now, _contestLead)) {
            if (!FirstTimeFor("contest|" + due.key)) continue;
            emit ReminderDue(QString("Contest %1: %2").arg(InText(due.minutesUntil), QString::fromStdString(due.event.title)), 0.0, 1);
        }
    }
}

void ReminderService::LoadCachedContests() {
    QFile file(CacheFile());
    if (!file.open(QIODevice::ReadOnly)) return;
    const QByteArray bytes = file.readAll();
    // The feed carries no year, so the parse uses today's date; contests that have finished are dropped.
    auto parsed = hl2::swl::ParseContestRss(std::string_view(bytes.constData(), static_cast<size_t>(bytes.size())), NowUtc());
    const auto now = NowUtc();
    parsed.erase(std::remove_if(parsed.begin(), parsed.end(), [now](const hl2::swl::CalendarEvent& e) { return e.end <= now; }), parsed.end());
    std::sort(parsed.begin(), parsed.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    _contests = std::move(parsed);
    const QFileInfo info(CacheFile());
    _contestStatus = QString("%1 contests, calendar from %2").arg(_contests.size()).arg(info.lastModified().toString("d MMM HH:mm"));
}

void ReminderService::RefreshContests(bool force) {
    if (_reply) return;
    const QFileInfo info(CacheFile());
    if (!force && info.exists() && info.lastModified().secsTo(QDateTime::currentDateTime()) < 12 * 3600) return;
    _contestStatus = "Downloading the contest calendar...";
    emit ContestsUpdated();
    QNetworkRequest request{QUrl(QString::fromLatin1(kContestFeed))};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    _reply = _network->get(request);
    connect(_reply, &QNetworkReply::finished, this, [this] {
        QNetworkReply* reply = _reply;
        _reply = nullptr;
        reply->deleteLater();
        const QByteArray bytes = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        const auto parsed = hl2::swl::ParseContestRss(std::string_view(bytes.constData(), static_cast<size_t>(bytes.size())), NowUtc());
        if (parsed.empty()) {   // a web error page would parse to nothing: keep the copy already held
            _contestStatus = _contests.empty() ? "The contest calendar could not be downloaded." : _contestStatus + " (the latest download failed)";
            emit ContestsUpdated();
            return;
        }
        QDir().mkpath(QFileInfo(CacheFile()).absolutePath());
        QFile file(CacheFile());
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) file.write(bytes);
        LoadCachedContests();
        emit ContestsUpdated();
    });
}

} // namespace hl2::gui
