#include "contact_distance.hpp"

#include <cmath>
#include <string>

#include <QHash>
#include <QLocale>
#include <QSettings>

#include "hl2/logbook/dxcc_lookup.hpp"
#include "hl2/logbook/geo_math.hpp"
#include "hl2/logbook/heard_report.hpp"

namespace hl2::gui {

namespace {

constexpr double kKmPerMile = 1.609344;

QString Whole(double value) { return QLocale(QLocale::English).toString(static_cast<qlonglong>(std::llround(value))); }

// Kept: finding a callsign's country means searching the whole prefix list, and a log has the same calls again and again.
HomePosition CountryCentre(const QString& call, bool elevenMetres) {
    static QHash<QString, HomePosition> known;
    const QString key = (elevenMetres ? QStringLiteral("11:") : QString()) + call;
    auto found = known.constFind(key);
    if (found == known.constEnd()) {
        if (known.size() > 20000) known.clear();
        const std::optional<std::string> onBand = elevenMetres ? std::optional<std::string>("11M") : std::nullopt;
        found = known.insert(key, hl2::logbook::LookupLatLon(call.toStdString(), onBand));
    }
    return *found;
}

}  // namespace

HomePosition ReadHomeLocation() {
    const QSettings settings;
    if (!settings.contains("stats/homeLat") || !settings.contains("stats/homeLon")) return std::nullopt;
    return std::make_pair(settings.value("stats/homeLat").toDouble(), settings.value("stats/homeLon").toDouble());
}

std::optional<ContactDistance> FindContactDistance(const QString& call, const QString& band, const QString& grid,
                                                     const HomePosition& home) {
    if (!home) return std::nullopt;
    auto position = hl2::logbook::MaidenheadCentre(grid.trimmed().toStdString());
    const bool fromGrid = position.has_value();
    if (!position) {
        const QString callsign = call.trimmed().toUpper();
        if (callsign.isEmpty()) return std::nullopt;
        position = CountryCentre(callsign, band.compare(QLatin1String("11M"), Qt::CaseInsensitive) == 0);
    }
    if (!position) return std::nullopt;

    const auto [lat, lon] = *home;
    return ContactDistance{hl2::logbook::HaversineKm(lat, lon, position->first, position->second),
                           hl2::logbook::InitialBearingDeg(lat, lon, position->first, position->second), !fromGrid};
}

QString ShortDistance(const ContactDistance& d) {
    return QStringLiteral("%1%2 km / %3 mi").arg(d.approximate ? QStringLiteral("~") : QString(), Whole(d.km), Whole(d.km / kKmPerMile));
}

QString DistanceLine(const ContactDistance& d) {
    const int bearing = static_cast<int>(std::lround(d.bearingDeg)) % 360;
    QString line = QStringLiteral("Distance: %1 km (%2 mi), beam %3%4").arg(Whole(d.km), Whole(d.km / kKmPerMile)).arg(bearing).arg(QChar(0x00B0));
    if (d.approximate) line += QStringLiteral(" - approx., to the country's centre");
    return line;
}

} // namespace hl2::gui
