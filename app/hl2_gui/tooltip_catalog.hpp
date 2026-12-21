#pragma once

#include <QString>

class QApplication;
class QWidget;

// Central tooltip catalogue, 2026-09-25 (user: "update the tooltips in the app so it covers everything in the app").
//
// Rather than sprinkling setToolTip() over ~800 controls (and forgetting the next one that gets added), every control
// is described in ONE table (tooltip_catalog_data.cpp) keyed by the text the user sees: a button's or check box's
// text, a group box's title, a tab's title, or - for spin boxes, combo boxes, sliders and line edits - the label
// next to it (the QFormLayout row label, or the label just before it in a row). An application-wide event filter
// looks the text up the first time the pointer rests on a control and shows it. A control that already has its own
// setToolTip() text keeps it; the catalogue only fills gaps. "Enable tooltips" (Settings > Display) switches it all off.
//
// Keys are matched case-insensitively with '&', a trailing ':' and extra spaces ignored. An entry may be written as
// "Group title/Control text" to describe a control differently inside one group (e.g. "CFC/Enable"); the plain
// "Control text" entry is the fallback. Custom-drawn widgets use "@ClassName".
namespace hl2::gui {

/// Installs the hover filter on the application (call once, after the QApplication exists).
void InstallTooltipCatalog(QApplication* app);

/// Master switch behind "Enable tooltips" - off suppresses catalogue tooltips too.
void SetTooltipCatalogEnabled(bool enabled);

/// Whether it is on, for widgets that paint their own buttons and so show those tips themselves.
[[nodiscard]] bool TooltipCatalogEnabled();

/// The catalogue text for a control, or an empty string if it has none. Exposed for tests.
[[nodiscard]] QString CatalogTooltipFor(QWidget* widget);

/// The same, broken into lines as the pop-up shows it (for places that show the text themselves, such as menu items).
[[nodiscard]] QString WrappedCatalogTooltipFor(QWidget* widget);

/// Developer aid: walks every control that currently exists (call after opening the windows) and writes one line to
/// `outputPath` for each button, box, slider or group that still has no tooltip of its own and none in the catalogue.
/// Returns how many were listed. Run it with the environment variable HL2_TOOLTIP_AUDIT=<file> (see main.cpp).
int WriteTooltipAudit(const QString& outputPath);

/// Normalises a label into a catalogue key ('&' removed, trailing ':' dropped, lower-cased, spaces collapsed).
[[nodiscard]] QString NormalizeTooltipKey(const QString& text);

/// Looks a normalised key up in the catalogue directly (no widget needed). Empty if absent. Exposed for tests.
[[nodiscard]] QString CatalogTooltipForKey(const QString& key);

} // namespace hl2::gui
