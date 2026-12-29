#pragma once

#include <functional>
#include <utility>
#include <vector>

#include <QString>

namespace hl2::gui {

/// What the main window's SWR button has measured so far: the small chart window and the HUD both draw from this.
struct QuickSwrState {
    int generation = 0;   // goes up at the start of every sweep, so a chart knows to clear itself
    QString band;
    double startMhz = 0.0;
    double stopMhz = 0.0;
    double markerMhz = 0.0;
    bool running = false;
    std::vector<std::pair<double, double>> points;   // frequency in MHz, SWR
    std::vector<std::pair<double, double>> reference;   // the last finished sweep of this band, drawn faintly behind (empty: none)
    QString referenceLabel;                              // e.g. "Last sweep 2026-12-21"
};

/// Where the figures come from (set once by the main window).
inline std::function<QuickSwrState()>& QuickSwrSource() {
    static std::function<QuickSwrState()> source;
    return source;
}
inline void SetQuickSwrSource(std::function<QuickSwrState()> source) { QuickSwrSource() = std::move(source); }

/// Where the chart is shown (0 the strip under the spectrum, 1 a HUD, 2 a small window): the HUD's right-click menu changes it (set once by the main window).
inline std::function<void(int)>& QuickSwrModeChanger() {
    static std::function<void(int)> changer;
    return changer;
}

} // namespace hl2::gui
