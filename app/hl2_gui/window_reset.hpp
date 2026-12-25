#pragma once

// "Reset the window layout and HUDs" (user, 2026-11-27): the installer asks, and on a Yes leaves a request in the settings. The program
// carries it out at its next start, before any window is made: every window goes back to its default place, size and docking, no window
// but the usual ones opens, and custom HUDs and meter groups are replaced by the starting set. Window options (what a list shows, title
// sizes...), the callsign, radio, audio and everything else stay. What is removed is first copied to a backup file.

#include <QSettings>
#include <QString>

namespace hl2::gui {

/// Written by the installer (installer/optional_models.nsh uses the same name).
inline constexpr const char* kWindowResetRequestKey = "installer/resetWindowsAndHuds";

/// What a fresh install starts with open besides the usual windows: the TX Meters and RX Meters windows. Their ticks in Settings
/// ("windows to open at start") are set too, so they show what happens and can be unticked.
void OpenDefaultWindows(QSettings& settings);

/// The meters a fresh install starts with (user, 2026-12-23): every separate meter (the Classic layout) in the TX and RX Meters
/// windows open too, with power and SWR inside TX Meters. Only for a fresh install: a layout reset keeps the chosen meter layouts.
void SetFreshInstallMeters(QSettings& settings);

/// Whether this setting is part of the window layout or of the custom HUDs.
[[nodiscard]] bool IsWindowLayoutSettingKey(const QString& key);

/// Carries out a requested reset on `settings`, copying what it removes into `backup` first (when given). The request is used up.
/// Returns how many settings were removed; 0 and no change when no reset was asked for.
int ApplyRequestedWindowReset(QSettings& settings, QSettings* backup = nullptr);

/// "Reset noise reduction" (user, 2026-12-14), asked by the installer the same way: the receive noise reduction settings of
/// RX1 and RX2 go back to the app's defaults. Transmit noise reduction is left: it is matched to the user's own microphone.
inline constexpr const char* kNoiseResetRequestKey = "installer/resetNoiseReduction";

[[nodiscard]] bool IsReceiveNoiseSettingKey(const QString& key);

/// As ApplyRequestedWindowReset: backs up, removes, uses up the request. Returns how many settings were removed.
int ApplyRequestedNoiseReset(QSettings& settings, QSettings* backup = nullptr);

} // namespace hl2::gui
