#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QVector>

// Logbook > Maps > Propagation (2026-09-26): the QtCore-only part - reading the public ionosonde list published by prop.kc2g.com
// (each entry is a measuring station with its maximum usable frequency) and turning it into what the map page draws. The program fetches
// the list itself and hands the result to the page, because the server does not allow a web page to read it directly (no CORS header),
// and because the page used to look for plain lat/lon fields while the feed nests them inside a "station" object as text with
// longitudes 0..360 - so the map stayed empty.
namespace hl2::gui {

struct PropStation {
    QString code;        ///< "AU930"
    QString name;        ///< "Austin, TX, USA"
    double lat = 0.0;    ///< -90..90
    double lon = 0.0;    ///< -180..180
    double mufd = 0.0;   ///< maximum usable frequency for a 3000 km path, MHz
    bool hasFof2 = false;
    double fof2 = 0.0;   ///< critical frequency of the F2 layer, MHz
    QDateTime time;      ///< when it was measured (UTC)
};

/// Reads the feed. Entries are skipped when they have no MUF, no usable position, or are older than `maxAgeMinutes` before `nowUtc`
/// (the feed keeps stations that stopped reporting months ago). Returns an empty list for anything that is not the expected JSON.
[[nodiscard]] QVector<PropStation> ParsePropagationJson(const QByteArray& json, const QDateTime& nowUtc, int maxAgeMinutes = 360);

/// The JavaScript call that hands `stations` to the map page: renderPropMap({stations:[{code,name,lat,lon,mufd,fof2}...], fetchedAt: ms}).
[[nodiscard]] QString PropagationToScript(const QVector<PropStation>& stations, qint64 fetchedAtMs);

} // namespace hl2::gui
