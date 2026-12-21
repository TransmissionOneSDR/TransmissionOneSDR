#pragma once

// All HUD displays are switched off while the Antenna Designer or the Antenna Analyzer is open (user, 2026-10-27) and come back when both are
// closed. Nothing about the HUDs is changed or saved: every HUD (the custom meter groups and the caption subtitles) simply stays hidden
// while this is set, and its own "wanted" state is untouched. GUI thread only. Set by MainWindow::UpdateHudSuspension.
// The same holds while the user has hidden every HUD with the View > Hide All HUDs key (user, 2026-10-31); that choice is not saved, so the
// HUDs are back at the next start.
namespace hl2::gui {

inline bool& HudsSuspendedFlag() {
    static bool suspended = false;
    return suspended;
}
inline bool& HudsHiddenByUserFlag() {
    static bool hidden = false;
    return hidden;
}

[[nodiscard]] inline bool HudsSuspended() { return HudsSuspendedFlag() || HudsHiddenByUserFlag(); }
inline void SetHudsSuspended(bool suspended) { HudsSuspendedFlag() = suspended; }
inline void SetHudsHiddenByUser(bool hidden) { HudsHiddenByUserFlag() = hidden; }

// Console performance mode: the meter windows (not only HUDs) and the floating panels that show only on transmit are kept away too.
inline bool& MeterWindowsAwayFlag() {
    static bool away = false;
    return away;
}
[[nodiscard]] inline bool MeterWindowsAway() { return MeterWindowsAwayFlag(); }
inline void SetMeterWindowsAway(bool away) { MeterWindowsAwayFlag() = away; }

} // namespace hl2::gui
