#include "place_lookup.hpp"

#include "radio_constants.hpp"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QLocale>

#include <cmath>
#include <mutex>

namespace hl2::gui {

namespace {

// Lower case without accents, so "sao paulo" finds "São Paulo".
QString Folded(const QString& text) {
    QString out;
    for (const QChar c : text.normalized(QString::NormalizationForm_D))
        if (!c.isMark()) out += c.toLower();
    return out.simplified();
}

QString CountryName(const QString& code) {
    const QLocale::Territory territory = QLocale::codeToTerritory(code);
    return territory == QLocale::AnyTerritory ? code : QLocale::territoryToString(territory);
}

} // namespace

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
    return QString("%1%2, %3").arg(wholeSquare ? "~" : "", found->name, CountryName(found->country));
}

std::optional<FoundPlace> PlaceList::Find(const QString& text) const {
    const int comma = text.lastIndexOf(',');
    const QString name = Folded(comma < 0 ? text : text.left(comma));
    QString country = comma < 0 ? QString() : Folded(text.mid(comma + 1));
    if (country == "uk") country = "gb";
    if (country == "usa") country = "us";
    if (name.size() < 3) return std::nullopt;   // two letters are a call sign prefix
    const Place* whole = nullptr;
    const Place* start = nullptr;
    for (const Place& p : _places) {
        if (p.folded.isEmpty()) p.folded = Folded(p.name);
        const bool same = p.folded == name;
        if (!same && (name.size() < 4 || !p.folded.startsWith(name))) continue;
        if (!country.isEmpty() && Folded(p.country) != country && !Folded(CountryName(p.country)).startsWith(country)) continue;
        const Place*& best = same ? whole : start;
        if (!best || p.population > best->population) best = &p;
    }
    const Place* found = whole ? whole : start;
    if (!found) return std::nullopt;
    return FoundPlace{QString("%1, %2").arg(found->name, CountryName(found->country)), found->lat, found->lon};
}

const PlaceList& ShippedPlaces() {
    static const PlaceList list = [] {
        QFile file(QCoreApplication::applicationDirPath() + "/resources/places.tsv");
        return PlaceList(file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray());
    }();
    return list;
}

QString PlaceForGrid(const QString& grid) {
    const PlaceList& list = ShippedPlaces();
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
