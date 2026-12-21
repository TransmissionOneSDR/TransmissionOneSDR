#pragma once

#include <vector>

#include <functional>

#include <QSettings>
#include <QString>
#include <QStringList>

#include "custom_meters_window.hpp"
#include "settings_links.hpp"

class QMenu;

namespace hl2::gui {

/// "Free on desktop" is on by default (2026-11-30). Done once: HUDs that have it saved as off take the new default. One switched
/// off after that stays off.
void ApplyFreeDesktopDefault(QSettings& settings);

class MeterWidget;

/// What the right-click menu of a HUD / custom meter window needs besides the group's current look.
struct HudOptionsMenuHooks {
    std::function<void()> changed;      // a setting was written: apply it to the window and refresh Settings > Display > Custom Meters
    std::function<void()> chooseFont;   // "Choose font..." (a dialog, so the caller owns it)
    std::function<void()> resetSize;    // a HUD only (its size is otherwise dragged with its grip)
    std::function<void()> hideWindow;   // "Hide this window" (unticks "Show window")
    std::function<void()> allOptions;   // "This HUD's settings..." / "This window's settings..."
};

/// What the right-click landed on, so the menu offers only what applies to it.
struct HudOptionsMenuContent {
    bool meterOptions = true;   // meter style: only for meters
    bool textOptions = true;    // the font: not for a graphic EQ, which has looks of its own
    std::vector<SettingsLink> links;   // the settings of what these items show (settings_links.hpp)
};

/// Fills `menu` with the options of one custom meter group - the same ones as its box in Settings > Display > Custom Meters, written to
/// the same `customMeters/*` keys. `display` is the group's current look; `meterStyles` the styles offered besides the app's own.
/// Options that only mean something for a HUD are left out when the group is not one.
void FillHudOptionsMenu(QMenu& menu, const QString& groupId, const CustomMeterGroupDisplay& display, const QStringList& meterStyles,
                        const HudOptionsMenuHooks& hooks, const HudOptionsMenuContent& content = {});


/// Puts the looks of a graphic EQ item at the top of a HUD's menu (right-click on the EQ itself). `chosen` gets the item's new look,
/// gradient fills and animation. With `lowPower` (Low power mode stops every animation) the Animate line says so and is greyed out.
void InsertHudEqLookChoices(QMenu& menu, const QString& heading, const QStringList& lookNames, int look, bool gradient, bool animate,
                            const std::function<void(int look, bool gradient, bool animate)>& chosen, bool lowPower = false);

/// Puts a voice keyer's own choices at the top of a HUD menu: button columns, how long Arm stays on (only while the Arm safeguard is on),
/// and opening the Voice Keyer window. Nothing here sends a clip, and the safeguard itself is only changed in the item's Settings dialog.
void InsertHudVoiceKeyerChoices(QMenu& menu, int columns, int armSecs, bool requireArm, const std::function<void(int columns, int armSecs)>& chosen,
                                const std::function<void()>& openWindow);

/// Puts an antenna switch's own choices at the top of a HUD menu: how its port buttons are laid out, which extra lines it shows, and
/// opening the Antenna Switch window. Nothing here switches an antenna.
void InsertHudAntennaChoices(QMenu& menu, int columns, bool showAuto, bool showWifi,
                             const std::function<void(int columns, bool showAuto, bool showWifi)>& chosen, const std::function<void()>& openWindow);

} // namespace hl2::gui
