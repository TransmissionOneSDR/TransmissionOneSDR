#pragma once

#include <optional>

#include <QByteArray>
#include <QDateTime>
#include <QString>

namespace hl2::gui {

/// The local time where a station is, worked out from its callsign (and its grid locator when one is known).
struct ContactTime {
    QString call;
    QString country;
    QByteArray zone;              // a QTimeZone id; empty when the country spans several zones and the place is unknown
    bool approximate = false;     // the zone was chosen from a position, or is only a whole-hour estimate
    bool hasPosition = false;        // only where the callsign or grid gives a fair idea of where they are
    double latitude = 0.0, longitude = 0.0;
    int earliestOffset = 0;       // seconds from UTC; used for the range when `zone` is empty
    int latestOffset = 0;
};

/// Empty when the callsign's country is not known. `band` as in the logbook ("11M" reads CB numbers).
[[nodiscard]] std::optional<ContactTime> FindContactTime(const QString& call, const QString& band, const QString& grid,
                                                         const QDateTime& utc);

/// "Their time: 08:42 Sun, Japan (UTC+9), Day"
[[nodiscard]] QString ContactTimeLine(const ContactTime& contact, const QDateTime& utc);

/// The name on the Contact clock: the call, marked when the time is an estimate.
[[nodiscard]] QString ContactClockName(const ContactTime& contact);

/// Whether a grid square entered while the log held `gridCall` still applies to `call` (the same call, or still being typed).
[[nodiscard]] bool GridBelongsTo(const QString& gridCall, const QString& call);

/// The station last entered in the log or picked from a spot, for the Contact clock.
void SetLastContact(const QString& call, const QString& band, const QString& grid = {});
[[nodiscard]] std::optional<ContactTime> LastContactTime(const QDateTime& utc);

/// A station has just been picked from a spot: its clock flashes, as the spot lists do when a spot arrives.
void FlashLastContact();
inline constexpr qint64 kContactFlashMs = 10000;   // how long it goes on flashing
inline constexpr qint64 kContactPulseMs = 1000;    // one flash
/// How strongly the Contact clock is lit at `nowMs`: each flash starts at 1 and fades, until kContactFlashMs after the pick.
[[nodiscard]] double ContactFlash(qint64 nowMs);

/// The next sunrise or sunset at a place, to the minute.
struct SunNews {
    bool upNow = false;      // the sun is above the horizon there
    QDateTime next;          // when that changes (UTC); invalid if not within a day (polar summer or winter)
    bool greyline = false;   // within 45 minutes of dawn or dusk, when long-distance paths are often at their best
};
[[nodiscard]] SunNews SunAt(double latitude, double longitude, const QDateTime& utc);

/// Within 45 minutes of sunrise or sunset there.
[[nodiscard]] bool IsGreyline(double latitude, double longitude, const QDateTime& utc);

/// For a column in a spot list: "21:00", "~21:00" (an estimate), "07-12h" (zone unknown) or empty; " · grey line" is added at dawn and dusk there.
[[nodiscard]] QString ShortContactTime(const QString& call, const QString& band, const QDateTime& utc);

} // namespace hl2::gui
