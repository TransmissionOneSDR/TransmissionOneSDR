#pragma once

#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

#include <QObject>
#include <QString>

#include "hl2/swl/calendar_events.hpp"
#include "hl2/swl/eibi.hpp"
#include "hl2/swl/reminders.hpp"

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace hl2::gui {

/// Reminders (user, 2026-10-31): shortwave broadcasts the operator watches, ham contests from the WA7BNM calendar, and events the operator
/// adds (special-event stations, CB competitions, nets). Checks every 30 seconds and raises each reminder once, a little before it starts.
/// Everything is saved under "reminders/" in the settings.
class ReminderService : public QObject {
    Q_OBJECT
public:
    /// Gives the shortwave schedule (null while it is not loaded).
    using ScheduleLookup = std::function<const std::vector<hl2::swl::EibiEntry>*()>;

    ReminderService(ScheduleLookup schedule, QObject* parent);

    [[nodiscard]] const std::vector<hl2::swl::SwlWatch>& Watches() const { return _watches; }
    void AddWatch(const hl2::swl::SwlWatch& watch);
    void RemoveWatch(size_t index);
    [[nodiscard]] bool IsWatched(const hl2::swl::EibiEntry& entry) const;
    void RemoveWatchesFor(const hl2::swl::EibiEntry& entry);

    [[nodiscard]] const std::vector<hl2::swl::CalendarEvent>& OwnEvents() const { return _own; }
    void AddOwnEvent(const hl2::swl::CalendarEvent& event);
    void ReplaceOwnEvent(size_t index, const hl2::swl::CalendarEvent& event);
    void RemoveOwnEvent(size_t index);

    [[nodiscard]] const std::vector<hl2::swl::CalendarEvent>& Recordings() const { return _recordings; }
    void AddRecording(const hl2::swl::CalendarEvent& event);
    void ReplaceRecording(size_t index, const hl2::swl::CalendarEvent& event);
    void RemoveRecording(size_t index);
    /// The main window says whether it started the recording it was asked for, so the end is only acted on for one that began.
    void RecordingBegan(bool began);

    [[nodiscard]] const std::vector<hl2::swl::CalendarEvent>& Contests() const { return _contests; }
    [[nodiscard]] bool ContestAlertsOn() const { return _contestAlerts; }
    void SetContestAlerts(bool on);
    [[nodiscard]] int ContestLeadMinutes() const { return _contestLead; }
    void SetContestLeadMinutes(int minutes);
    [[nodiscard]] int OwnLeadMinutes() const { return _ownLead; }
    void SetOwnLeadMinutes(int minutes);
    [[nodiscard]] QString ContestStatus() const { return _contestStatus; }

    /// Downloads the contest calendar (at most every 12 hours unless `force`).
    void RefreshContests(bool force);

signals:
    /// A reminder is due. `freqKhz` is the broadcast's frequency for a shortwave one (a click on the alert line tunes to it), 0 otherwise.
    void ReminderDue(const QString& text, double freqKhz, int receiver);
    void ContestsUpdated();
    /// A scheduled recording's time has come (its slot is under way now) / has ended.
    void RecordingStart(const hl2::swl::CalendarEvent& slot);
    void RecordingStop();

private:
    void Tick();
    void RecordingTick();
    void SaveRecordings() const;
    void LoadCachedContests();
    void SaveWatches() const;
    void SaveOwn() const;
    bool FirstTimeFor(const std::string& key);

    ScheduleLookup _schedule;
    std::vector<hl2::swl::SwlWatch> _watches;
    std::vector<hl2::swl::CalendarEvent> _own;
    std::vector<hl2::swl::CalendarEvent> _contests;
    std::vector<hl2::swl::CalendarEvent> _recordings;
    std::string _activeRecordingKey;   // the slot being recorded now (empty = none)
    std::chrono::sys_seconds _activeRecordingEnd{};
    std::string _lastStartedKey;       // the slot already started once, so a failed start is not retried every few seconds
    QTimer* _recordTimer = nullptr;
    bool _contestAlerts = false;
    int _contestLead = 30;
    int _ownLead = 15;
    QString _contestStatus;
    std::unordered_set<std::string> _fired;
    QTimer* _timer = nullptr;
    QNetworkAccessManager* _network = nullptr;
    QNetworkReply* _reply = nullptr;
};

} // namespace hl2::gui
