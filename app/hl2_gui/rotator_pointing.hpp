#pragma once

#include <functional>
#include <optional>

#include <QString>

#include "contact_distance.hpp"
#include "place_lookup.hpp"

class QMenu;
class QAbstractItemView;

// Point the antenna at a station (2026-12-28): from a call sign or grid square to a bearing, and the right-click menu that
// does it from the lists of spots, decodes and contacts.
namespace hl2::gui {

struct PointSpec {
    QString call;
    QString grid;
    QString band;   // only "11M" matters: 11 metre call signs have their own countries
};

[[nodiscard]] bool LooksLikeGrid(const QString& text);
/// Home for bearings: the home location from Settings, else the home or WSPR grid square.
[[nodiscard]] HomePosition RotatorHomeLocation();
/// From the grid square if there is one, else the call sign's country. Short path.
[[nodiscard]] std::optional<ContactDistance> FindPointTarget(const PointSpec& spec, const HomePosition& home);
struct TypedTarget {
    ContactDistance distance;
    QString place;   // "Town, Country" when the words were a town's name, else empty
};
/// What was typed to point at: a grid square, a town, else a call sign or prefix.
[[nodiscard]] std::optional<TypedTarget> FindTypedTarget(const QString& text, const QString& band, const PlaceList& places,
                                                         const HomePosition& home);
/// The sending station, and its grid square if it gave one, from an FT8/FT4 style message ("CQ DX K1ABC FN42", "G4XYZ K1ABC -12").
[[nodiscard]] PointSpec DecodeSender(const QString& message);
[[nodiscard]] inline int LongPath(int bearing) { return (bearing + 180) % 360; }

/// Set by the main window: whether a rotator is connected, and how to turn it.
struct RotatorMenuHooks {
    std::function<bool()> connected;
    std::function<void(int)> goTo;
};
void SetRotatorMenuHooks(RotatorMenuHooks hooks);

/// Adds "Point antenna at ..." and "... long path" to a menu. Adds nothing without a connected rotator or a known place.
bool AddPointAntennaActions(QMenu& menu, const PointSpec& spec);

/// Right-clicking a row then offers the two actions. A row with nothing to offer behaves as before. A table with a menu of its
/// own calls AddPointAntennaActions instead.
void AttachPointAntennaMenu(QAbstractItemView* list, std::function<PointSpec(int row)> specForRow);

} // namespace hl2::gui
