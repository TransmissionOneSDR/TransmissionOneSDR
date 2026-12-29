#pragma once

#include <QIcon>

class QColor;

// Nav rail icons, 2026-08-03 - closes the "no icon asset pipeline yet"
// gap the nav-rail redesign shipped with (see main_window.cpp's own
// BuildUi remarks). Deliberately NOT a file-based asset pipeline
// (bundled SVG/PNG via Qt's resource system) - for a small, fixed
// 8-icon set, hand-drawing simple Fluent-style line icons directly with
// QPainter is zero new dependencies (no qtsvg, no .qrc, no external
// files to ship/version) and guaranteed-correct rendering (no missing-
// glyph risk the way an icon-font codepoint could be). A real file-based
// pipeline (qtsvg + .qrc, letting a non-programmer swap icon files
// later) is a legitimate future upgrade if ever wanted, not done here.
namespace hl2::gui::icons {

enum class NavIcon {
    Receive,
    Favorites,
    // Repurposed 2026-08-13 (GUI-parity Phase 2) - never actually used by
    // the old dock-based BuildUi (the Spectrum group was the one non-
    // closable central widget, never registered via addDockPage), so its
    // existing 4-bar "equalizer" glyph is reused for the new TX Meters
    // toolbar button instead of adding a near-duplicate icon.
    Spectrum, // now means "Meters" (TX)
    Transmit,
    GraphicEq,
    Cfc,
    Dexp,
    AntennaSwitch,
    Amplifier,
    Settings,
    // New for the Phase 2 top-bar icon toolbar.
    Controls,
    RxMeters,
    // Logbook Phase 1 (2026-08-13, the project plan).
    Logbook,
};

/// Renders one nav icon at the given pixel size, single-color stroke
/// (matches the nav rail's own QSS-driven color - drawn once per
/// checked/unchecked/hover state via QIcon's own state modes, not
/// re-rendered per repaint).
[[nodiscard]] QIcon MakeNavIcon(NavIcon icon, int sizePx, const QColor& normalColor, const QColor& checkedColor);

} // namespace hl2::gui::icons
