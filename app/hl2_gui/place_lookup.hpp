#pragma once

// The nearest town and its country for a Maidenhead grid square (2026-12-18), from resources/places.tsv: towns over 15,000 people,
// from GeoNames (geonames.org, CC BY 4.0). Works offline.

#include <QString>

#include <optional>
#include <vector>

namespace hl2::gui {

struct FoundPlace {
    QString name;      // "Town, Country"
    double lat = 0.0, lon = 0.0;
};

class PlaceList {
public:
    /// tsv: one place per line, "name  latitude  longitude  country code  population", tab separated.
    explicit PlaceList(const QByteArray& tsv);

    /// "Town, Country" for the middle of the square at lat/lon. A four-character square is about 150 km across, so its largest town
    /// is given, marked "~". Empty where no town is near (at sea).
    [[nodiscard]] QString Describe(double lat, double lon, bool wholeSquare) const;

    /// A town by its name, ignoring capitals and accents; "London, Canada" or "London, CA" picks the country. The whole name
    /// wins over the start of one (which needs four letters), and of several the largest is given.
    [[nodiscard]] std::optional<FoundPlace> Find(const QString& text) const;

private:
    struct Place {
        QString name;
        double lat = 0.0, lon = 0.0;
        QString country;   // ISO 3166 code
        long population = 0;
        mutable QString folded;   // the name as Find() compares it, made on first use
    };
    std::vector<Place> _places;
};

/// The list shipped beside the program, empty if it is missing.
[[nodiscard]] const PlaceList& ShippedPlaces();

/// Describe() for a grid square typed by a station, using the list shipped beside the program. Empty for a bad grid or no list.
[[nodiscard]] QString PlaceForGrid(const QString& grid);

} // namespace hl2::gui
