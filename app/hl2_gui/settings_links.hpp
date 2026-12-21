#pragma once

#include <vector>

#include <QString>
#include <QStringList>

class QTabWidget;
class QWidget;

// Right-click menu items that open Settings at the right place (2026-11-29, user: "have these link to the specific settings rather than
// just all settings"). A link names the tabs to open, by their titles, and optionally a part of the last page to scroll to.
namespace hl2::gui {

struct SettingsLink {
    QString label;      // the menu item, ending in "..."
    QStringList tabs;   // tab titles from the top of Settings down
    QString section;    // a group box title or a control's object name on that page; empty = the page itself
};

[[nodiscard]] SettingsLink SpectrumLookLink();
[[nodiscard]] SettingsLink Terrain3DLink(int rx);
[[nodiscard]] SettingsLink ReceiverLink(int rx);
[[nodiscard]] SettingsLink MeterLookLink();

/// What a HUD (or custom meter window) item is: its kind and, for a meter, the reading it follows.
struct HudSettingsItem {
    int kind = 0;
    QString source;
};
/// The settings that belong to what these items show, in item order and without repeats. Items with nothing of their own in Settings
/// (band buttons, the camera, the beacon monitor...) add nothing.
[[nodiscard]] std::vector<SettingsLink> HudSettingsLinks(const std::vector<HudSettingsItem>& items);

/// Selects the link's tabs under `root`. Returns the part of the page to bring into view: the section when the link has one and it is
/// there, else the page. Null (with the tabs found so far selected) when a tab is missing.
QWidget* SelectSettingsPage(QTabWidget* root, const SettingsLink& link);

} // namespace hl2::gui
