#include "contact_time.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>

#include <QHash>
#include <QList>
#include <QLocale>
#include <QTimeZone>

#include "hl2/logbook/dxcc_lookup.hpp"
#include "hl2/logbook/geo_math.hpp"
#include "hl2/logbook/heard_report.hpp"   // MaidenheadCentre

namespace hl2::gui {
namespace {

// Parts of a country that the lookup names separately and that keep their own time, whatever their parent country keeps.
constexpr std::array<std::pair<const char*, const char*>, 16> kOwnZone{{{"Puerto Rico", "America/Puerto_Rico"},
                                                                       {"Virgin", "America/Puerto_Rico"},   // US and British: the same time
                                                                       {"American Samoa", "Pacific/Pago_Pago"},
                                                                       {"Am.Samoa", "Pacific/Pago_Pago"},
                                                                       {"Midway", "Pacific/Midway"},
                                                                       {"Wake", "Pacific/Wake"},
                                                                       {"Easter Is", "Pacific/Easter"},
                                                                       {"Galapagos", "Pacific/Galapagos"},
                                                                       {"Neth.Antilles", "America/Curacao"},
                                                                       {"Macquarie", "Australia/Hobart"},
                                                                       {"Canary", "Atlantic/Canary"},
                                                                       {"Azores", "Atlantic/Azores"},
                                                                       {"Madeira", "Atlantic/Madeira"},
                                                                       {"Alaska", "America/Anchorage"},
                                                                       {"Hawaii", "Pacific/Honolulu"},
                                                                       {"Kaliningrad", "Europe/Kaliningrad"}}};

// Countries with more than one zone where nearly everyone is in one of them.
constexpr std::array<std::pair<const char*, const char*>, 13> kMainZone{{{"ES", "Europe/Madrid"},
                                                                         {"PT", "Europe/Lisbon"},
                                                                         {"DE", "Europe/Berlin"},
                                                                         {"UA", "Europe/Kyiv"},
                                                                         {"CY", "Asia/Nicosia"},
                                                                         {"CN", "Asia/Shanghai"},
                                                                         {"MY", "Asia/Kuala_Lumpur"},
                                                                         {"UZ", "Asia/Tashkent"},
                                                                         {"NZ", "Pacific/Auckland"},
                                                                         {"PG", "Pacific/Port_Moresby"},
                                                                         {"AR", "America/Argentina/Buenos_Aires"},
                                                                         {"CL", "America/Santiago"},
                                                                         {"EC", "America/Guayaquil"}}};

// Too wide to guess from the callsign alone.
bool IsWide(const QString& country) {
    static const QStringList wide{"USA",    "United States", "Canada",     "Russia",   "European Russia", "Asiatic Russia", "Australia",
                                  "Brazil", "Mexico",        "Indonesia",  "Mongolia", "Kazakhstan",      "DR Congo",       "Kiribati"};
    return wide.contains(country);
}

QList<QByteArray> LookUpZones(const QString& country) {
    const auto iso = hl2::logbook::CountryNameToIso2(country.toStdString());
    if (!iso) return {};
    const QString code = QString::fromStdString(*iso);
    for (const auto& [name, zone] : kMainZone)
        if (code == QLatin1String(name) && QTimeZone(zone).isValid()) return {zone};
    const QLocale::Territory territory = QLocale::codeToTerritory(code);
    return territory == QLocale::AnyTerritory ? QList<QByteArray>{} : QTimeZone::availableTimeZoneIds(territory);
}

// Kept, because a spot list asks for hundreds at a time. GUI thread only.
QList<QByteArray> ZonesOf(const QString& country) {
    static QHash<QString, QList<QByteArray>> known;
    auto found = known.constFind(country);
    if (found == known.constEnd()) found = known.insert(country, LookUpZones(country));
    return *found;
}

// Kept: making a QTimeZone reads Windows' zone data, and a spot list asks for the same few hundreds of times. GUI thread only.
const QTimeZone& Zone(const QByteArray& id) {
    static QHash<QByteArray, QTimeZone> known;
    auto found = known.find(id);
    if (found == known.end()) found = known.insert(id, QTimeZone(id));
    return *found;
}

// The zone whose winter time is nearest the sun's time at `longitude`.
QByteArray NearestZone(const QList<QByteArray>& zones, double longitude, const QDateTime& utc) {
    QByteArray best;
    double bestGap = 1e9;
    for (const QByteArray& id : zones) {
        const double gap = std::abs(Zone(id).standardTimeOffset(utc) / 3600.0 - longitude / 15.0);
        if (gap < bestGap) {
            bestGap = gap;
            best = id;
        }
    }
    return best;
}

// Which zone (or range of hours) a place in a country keeps: everything in `found` that does not come from the callsign itself.
// False when there is nothing to go on.
bool ResolveZone(ContactTime& found, const std::optional<std::pair<double, double>>& position, bool located, const QDateTime& utc) {
    for (const auto& [part, zone] : kOwnZone) {   // before the locator: it could only pick from the parent country's zones
        if (found.country.contains(QLatin1String(part)) && Zone(zone).isValid()) {
            found.zone = zone;
            return true;
        }
    }

    const QList<QByteArray> zones = ZonesOf(found.country);

    // An overseas territory is listed under its parent country, whose time would be far out: estimate from its position.
    const auto estimate = [&](double longitude) {
        const int hours = std::clamp(static_cast<int>(std::lround(longitude / 15.0)), -12, 14);
        found.zone = QTimeZone(hours * 3600).id();
        found.approximate = true;
    };

    if (zones.isEmpty()) {
        if (!position) return false;
        estimate(position->second);
        return true;
    }

    int low = Zone(zones.front()).offsetFromUtc(utc), high = low;
    for (const QByteArray& id : zones) {
        const int offset = Zone(id).offsetFromUtc(utc);
        low = std::min(low, offset);
        high = std::max(high, offset);
    }

    if (low == high) {
        found.zone = zones.front();
    } else if (position && (located || !IsWide(found.country))) {
        found.zone = NearestZone(zones, position->second, utc);
        found.approximate = true;
    } else {
        found.earliestOffset = low;
        found.latestOffset = high;
        return true;
    }

    if (position && std::abs(Zone(found.zone).standardTimeOffset(utc) / 3600.0 - position->second / 15.0) > 3.5)
        estimate(position->second);
    return true;
}

QString Offset(int seconds) {
    const int minutes = std::abs(seconds) / 60;
    QString text = QStringLiteral("UTC%1%2").arg(seconds < 0 ? '-' : '+').arg(minutes / 60);
    if (minutes % 60 != 0) text += QStringLiteral(":%1").arg(minutes % 60, 2, 10, QLatin1Char('0'));
    return text;
}

}  // namespace

std::optional<ContactTime> FindContactTime(const QString& call, const QString& band, const QString& grid, const QDateTime& utc) {
    const std::string callsign = call.trimmed().toUpper().toStdString();
    const std::optional<std::string> onBand = band.isEmpty() ? std::nullopt : std::optional<std::string>(band.toUpper().toStdString());
    const auto country = hl2::logbook::LookupCountry(callsign, onBand);
    if (!country) return std::nullopt;

    ContactTime found;
    found.call = call.trimmed().toUpper();
    found.country = QString::fromStdString(*country);

    const auto locator = hl2::logbook::MaidenheadCentre(grid.trimmed().toStdString());
    const auto position = locator ? locator : hl2::logbook::LookupLatLon(callsign, onBand);
    if (position && (locator || !IsWide(found.country))) {
        found.hasPosition = true;
        found.latitude = position->first;
        found.longitude = position->second;
    }

    // The same place resolves the same way until the clocks change, which they do on a quarter hour.
    static QHash<QString, std::optional<ContactTime>> resolved;
    const QString key = QStringLiteral("%1|%2|%3|%4|%5")
                            .arg(found.country)
                            .arg(position ? position->first : 999.0)
                            .arg(position ? position->second : 999.0)
                            .arg(locator.has_value())
                            .arg(utc.toSecsSinceEpoch() / 900);
    if (resolved.size() > 4000) resolved.clear();
    auto known = resolved.constFind(key);
    if (known == resolved.constEnd()) {
        ContactTime place = found;
        const bool any = ResolveZone(place, position, locator.has_value(), utc);
        known = resolved.insert(key, any ? std::optional<ContactTime>(place) : std::nullopt);
    }
    if (!*known) return std::nullopt;
    ContactTime result = **known;
    result.call = found.call;
    return result;
}

QString ContactClockName(const ContactTime& contact) {
    return contact.approximate ? contact.call + QStringLiteral(" approx.") : contact.call;
}

bool GridBelongsTo(const QString& gridCall, const QString& call) {
    return gridCall.isEmpty() || call.startsWith(gridCall, Qt::CaseInsensitive) || gridCall.startsWith(call, Qt::CaseInsensitive);
}

namespace {
struct Last {
    QString call, band, grid;
};
Last& TheLast() {
    static Last last;
    return last;
}
qint64 flashedAt = 0;
}  // namespace

void FlashLastContact() { flashedAt = QDateTime::currentMSecsSinceEpoch(); }

double ContactFlash(qint64 nowMs) {
    const qint64 age = nowMs - flashedAt;
    if (flashedAt == 0 || age >= kContactFlashMs) return 0.0;
    return 1.0 - static_cast<double>(std::max<qint64>(age, 0) % kContactPulseMs) / kContactPulseMs;
}

void SetLastContact(const QString& call, const QString& band, const QString& grid) { TheLast() = {call, band, grid}; }

std::optional<ContactTime> LastContactTime(const QDateTime& utc) {
    const Last& last = TheLast();
    if (last.call.isEmpty()) return std::nullopt;
    // The clocks ask every time they are drawn, and the answer only changes with the contact or on a quarter hour (see
    // FindContactTime), so the callsign tables are searched once per quarter hour, not once per paint.
    static Last asked;
    static qint64 askedQuarter = -1;
    static std::optional<ContactTime> answer;
    const qint64 quarter = utc.toSecsSinceEpoch() / 900;
    if (quarter != askedQuarter || last.call != asked.call || last.band != asked.band || last.grid != asked.grid) {
        asked = last;
        askedQuarter = quarter;
        answer = FindContactTime(last.call, last.band, last.grid, utc);
    }
    return answer;
}

SunNews SunAt(double latitude, double longitude, const QDateTime& utc) {
    const qint64 now = utc.toSecsSinceEpoch();
    const auto up = [&](qint64 at) {
        const auto sun = hl2::logbook::SolarSubpoint(static_cast<double>(at));
        return hl2::logbook::IsDaylight(latitude, longitude, sun.lat, sun.lon);
    };
    SunNews news;
    news.upNow = up(now);
    for (int minute = 1; minute <= 24 * 60; ++minute) {
        if (up(now + minute * 60) == news.upNow) continue;
        news.next = QDateTime::fromSecsSinceEpoch(now + minute * 60, QTimeZone::UTC);
        news.greyline = minute <= 45;
        break;
    }
    for (int minute = 1; minute <= 45 && !news.greyline; ++minute) news.greyline = up(now - minute * 60) != news.upNow;
    return news;
}

bool IsGreyline(double latitude, double longitude, const QDateTime& utc) {
    const auto up = [&](int minutes) {
        const auto sun = hl2::logbook::SolarSubpoint(static_cast<double>(utc.toSecsSinceEpoch() + minutes * 60));
        return hl2::logbook::IsDaylight(latitude, longitude, sun.lat, sun.lon);
    };
    const bool now = up(0);
    return up(-45) != now || up(45) != now;
}

QString ShortContactTime(const QString& call, const QString& band, const QDateTime& utc) {
    const auto contact = FindContactTime(call, band, {}, utc);
    if (!contact) return {};
    const QDateTime now = utc.toUTC();
    const QString grey = contact->hasPosition && IsGreyline(contact->latitude, contact->longitude, now) ? QStringLiteral(" · grey line") : QString();
    if (contact->zone.isEmpty()) {
        return QStringLiteral("%1-%2h").arg(now.addSecs(contact->earliestOffset).toString(QStringLiteral("HH")),
                                            now.addSecs(contact->latestOffset).toString(QStringLiteral("HH"))) + grey;
    }
    return (contact->approximate ? QStringLiteral("~") : QString()) + now.toTimeZone(Zone(contact->zone)).toString(QStringLiteral("HH:mm")) + grey;
}

QString ContactTimeLine(const ContactTime& contact, const QDateTime& utc) {
    const QDateTime now = utc.toUTC();
    if (contact.zone.isEmpty()) {
        return QStringLiteral("Their time: %1 to %2, %3 (exact place unknown)")
            .arg(now.addSecs(contact.earliestOffset).toString(QStringLiteral("HH:mm")),
                 now.addSecs(contact.latestOffset).toString(QStringLiteral("HH:mm")), contact.country);
    }
    const QDateTime local = now.toTimeZone(QTimeZone(contact.zone));
    const int hour = local.time().hour();
    std::optional<SunNews> sun;
    if (contact.hasPosition) sun = SunAt(contact.latitude, contact.longitude, now);
    const bool day = sun ? sun->upNow : hour >= 6 && hour < 18;
    QString line = QStringLiteral("Their time: %1%2 %3, %4 (%5), %6")
        .arg(contact.approximate ? QStringLiteral("approx. ") : QString(), local.time().toString(QStringLiteral("HH:mm")),
             QLocale().toString(local.date(), QStringLiteral("ddd")), contact.country, Offset(local.offsetFromUtc()),
             day ? QStringLiteral("Day") : QStringLiteral("Night"));
    if (!sun) return line;
    if (sun->next.isValid()) {
        const qint64 minutes = now.secsTo(sun->next) / 60;
        line += QStringLiteral(". %1 at %2 (in %3h %4m)")
                    .arg(sun->upNow ? QStringLiteral("Sunset") : QStringLiteral("Sunrise"),
                         sun->next.toTimeZone(QTimeZone(contact.zone)).toString(QStringLiteral("HH:mm")))
                    .arg(minutes / 60)
                    .arg(minutes % 60);
    }
    if (sun->greyline) line += QStringLiteral(". Grey line now");
    return line;
}

} // namespace hl2::gui
