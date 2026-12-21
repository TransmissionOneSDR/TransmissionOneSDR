#pragma once

#include <functional>
#include <utility>
#include <vector>

#include <QString>

#include "settings_links.hpp"

class QAction;
class QMenu;
class QWidget;

namespace hl2::gui {

/// What the right-click menu of a window (or of a spectrum area) offers. The menu does not keep options of its own: it shows the tick boxes
/// and drop-down lists that already exist and works them as a click would, so the window and Settings always agree with it.
struct WindowOptionsSpec {
    /// Offer the tick boxes and drop-downs that are showing in the window. Left off for windows whose controls can key the transmitter or
    /// move station hardware: those are only ever worked in the window itself.
    bool ownControls = false;
    /// When not empty, only the window's own controls with these texts are offered (for a window whose other boxes are data, not options).
    std::vector<QString> onlyTexts;
    /// Options for this window that live in Settings: a menu title and the Settings control itself (looked up when the menu opens).
    std::vector<std::pair<QString, std::function<QWidget*()>>> settingsControls;
    /// Offer "Close this window".
    bool closable = true;
    /// Drop-downs whose choices are listed in the menu itself, under a heading (not in a submenu): the first thing in the menu.
    std::vector<std::pair<QString, std::function<QWidget*()>>> shownChoices;
    /// Menu items that open Settings where more of this window's options are (settings_links.hpp): each goes to its own page.
    std::vector<SettingsLink> settingsLinks;
    /// Actions of this window's own, put first in the menu. Only ones that cannot key the transmitter or move station hardware.
    std::function<void(QMenu&)> extra;
};

/// Right-clicking `target` where nothing else uses the click now opens its options menu. Items with a right-click menu of their own keep it.
void EnableWindowOptionsMenu(QWidget* target, WindowOptionsSpec spec);

/// How a settings link is followed (set once by the main window). Without it the links are left out.
void SetWindowOptionsSettingsOpener(std::function<void(const SettingsLink&)> open);
/// Adds the menu item for `link`, when there is a way to follow it.
void AddSettingsLinkAction(QMenu& menu, const SettingsLink& link);

/// Where a menu item gets the tooltip of the control it works, when the control has none of its own (set once by the main
/// window: the tooltip catalogue).
void SetWindowOptionsTooltipSource(std::function<QString(QWidget*)> source);

/// Gives a menu item a tooltip and makes its menu show them (a QMenu shows none unless told to).
void SetMenuItemTooltip(QMenu& menu, QAction* action, const QString& text);

/// How the menu's "Change to a HUD" works (set once by the main window).
struct WindowHudHooks {
    std::function<bool(int rx)> available;   // whether the RX1 / RX2 spectrum is on screen for a HUD to sit on
    std::function<void(QWidget* target, const QString& key, int rx)> change;
};
void SetWindowOptionsHudHooks(WindowHudHooks hooks);
/// `target` (which has an options menu) has a HUD that shows the same thing: its menu offers to change to it. `key` names which HUD.
void OfferHudInOptionsMenu(QWidget* target, const QString& key);

/// Controls inside `widget` are never offered in a menu (anything to do with transmitting).
void KeepOutOfOptionsMenu(QWidget* widget);

/// Takes a tick box, drop-down or simple button off the window and leaves it in the right-click menu only (the window needs `ownControls`).
/// The control still holds the setting and is worked as a click would. Never for anything that can transmit or move station hardware.
void MoveToOptionsMenu(QWidget* control);

/// Fills `menu` for `target` (the menu EnableWindowOptionsMenu shows; public for tests).
void FillWindowOptionsMenu(QMenu& menu, QWidget* target, const WindowOptionsSpec& spec);

} // namespace hl2::gui
