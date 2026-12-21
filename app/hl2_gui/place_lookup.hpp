#pragma once

// The nearest town and its country for a Maidenhead grid square (2026-12-18), from resources/places.tsv: towns over 15,000 people,
// from GeoNames (geonames.org, CC BY 4.0). Works offline.

#include <QString>

#include <vector>

namespace hl2::gui {

class PlaceList {
public:
    /// tsv: one place per line, "name  latitude  longitude  country code  population", tab separated.
    explicit PlaceList(const QByteArray& tsv);

    /// "Town, Country" for the middle of the square at lat/lon. A four-character square is about 150 km across, so its largest town
    /// is given, marked "~". Empty where no town is near (at sea).
    [[nodiscard]] QString Describe(double lat, double lon, bool wholeSquare) const;

private:
    struct Place {
        QString name;
        double lat = 0.0, lon = 0.0;
        QString country;   // ISO 3166 code
        long population = 0;
    };
    std::vector<Place> _places;
};

/// Describe() for a grid square typed by a station, using the list shipped beside the program. Empty for a bad grid or no list.
[[nodiscard]] QString PlaceForGrid(const QString& grid);

} // namespace hl2::gui
