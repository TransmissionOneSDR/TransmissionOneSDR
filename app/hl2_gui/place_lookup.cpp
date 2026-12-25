#include "place_lookup.hpp"

#include "radio_constants.hpp"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QLocale>

#include <cmath>
#include <mutex>

namespace hl2::gui {

PlaceList::PlaceList(const QByteArray& tsv) {
    for (const QByteArray& line : tsv.split('\n')) {
        const auto f = line.split('\t');
        if (f.size() < 5) continue;
        _places.push_back({QString::fromUtf8(f[0]), f[1].toDouble(), f[2].toDouble(), QString::fromLatin1(f[3]), f[4].trimmed().toLong()});
    }
}

QString PlaceList::Describe(double lat, double lon, bool wholeSquare) const {
    constexpr double kKmPerDegree = 111.2;
    constexpr double kTooFarKm = 300.0;
    const double eastScale = std::cos(lat * 3.14159265358979323846 / 180.0);
    const Place* nearest = nullptr;
    const Place* largest = nullptr;   // in a four-character square: 1 degree of latitude by 2 of longitude
    double nearestKm = kTooFarKm;
    for (const Place& p : _places) {
        const double north = p.lat - lat;
        double east = std::fmod(p.lon - lon + 540.0, 360.0) - 180.0;   // the short way round
        if (wholeSquare && std::abs(north) <= 0.5 && std::abs(east) <= 1.0 && (!largest || p.population > largest->population)) largest = &p;
        const double km = std::hypot(north, east * eastScale) * kKmPerDegree;
        if (km < nearestKm) {
            nearestKm = km;
            nearest = &p;
        }
    }
    const Place* found = largest ? largest : nearest;
    if (!found) return {};
    const QLocale::Territory territory = QLocale::codeToTerritory(found->country);
    const QString country = territory == QLocale::AnyTerritory ? found->country : QLocale::territoryToString(territory);
    return QString("%1%2, %3").arg(wholeSquare ? "~" : "", found->name, country);
}

QString PlaceForGrid(const QString& grid) {
    static const PlaceList list = [] {
        QFile file(QCoreApplication::applicationDirPath() + "/resources/places.tsv");
        return PlaceList(file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray());
    }();
    const QString g = grid.trimmed();
    // Looking a square up scans the whole list, and the Reporter sends a few hundred stations at once, many in the same squares: remember the answers.
    static std::mutex cacheMutex;
    static QHash<QString, QString> cache;
    {
        const std::lock_guard lock(cacheMutex);
        if (const auto hit = cache.constFind(g); hit != cache.constEnd()) return *hit;
    }
    const auto at = MaidenheadToLatLon(g);
    const QString found = at ? list.Describe(at->first, at->second, g.size() == 4) : QString();
    {
        const std::lock_guard lock(cacheMutex);
        constexpr int kMaxRemembered = 5000;   // far more squares than anyone sees; cleared rather than grown without end
        if (cache.size() >= kMaxRemembered) cache.clear();
        cache.insert(g, found);
    }
    return found;
}

} // namespace hl2::gui
