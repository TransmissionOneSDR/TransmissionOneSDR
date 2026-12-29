#pragma once

#include <QSettings>
#include <QString>
#include <QStringList>

// Saved layouts (2026-12-16): the places, sizes and open state of the windows, the HUD placements and the interface style, kept under a
// name. Windows write these when they close, so both saving and applying happen at a restart: the running program records what is wanted,
// closes (which saves everything), and the new one acts on it before any window reads its place.
namespace hl2::gui {

/// Whether a setting is part of a layout. What is IN a HUD or meter group is not: applying a layout must not undo meters added since.
[[nodiscard]] bool IsSavedLayoutKey(const QString& key);

/// The name as it is stored: trimmed, without slashes, at most 40 characters. Empty means it cannot be used.
[[nodiscard]] QString CleanLayoutName(const QString& name);
[[nodiscard]] QStringList SavedLayoutNames(QSettings& settings);
void DeleteSavedLayout(QSettings& settings, const QString& name);

/// Asked for now, done at the next start.
void RequestSaveLayout(QSettings& settings, const QString& name);
void RequestApplyLayout(QSettings& settings, const QString& name);
/// Called once at start-up, before any window exists.
// Closing the app writes the window layout and last frequency it has now, over anything just imported. These are kept aside
// and put in again at the next start.
void RequestImportedLayout(QSettings& from, QSettings& settings);
void RunLayoutRequest(QSettings& settings);

} // namespace hl2::gui