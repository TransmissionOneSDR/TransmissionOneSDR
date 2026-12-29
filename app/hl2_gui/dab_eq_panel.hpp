#pragma once

// DAB Radio's equaliser as drawn, in the window and on its HUD (user, 2026-12-24). The gains and looks are settings, so the two always
// agree; the sound is told of a change through DabBoardLink().

#include <array>
#include <functional>

#include <QWidget>

#include "dab_eq.hpp"

namespace hl2::gui {

/// The saved band gains, dB.
[[nodiscard]] std::array<int, DabEq::kBands> DabEqSavedGains();

class DabEqPanel : public QWidget {
public:
    /// On a HUD there is no row of choices, and the classic look is the graph alone.
    explicit DabEqPanel(bool hud, QWidget* parent = nullptr);
    /// The next of the display styles (the HUD's button).
    static void NextStyle();
    static constexpr int kHudHeight = 170;

private:
    void Sync();   // takes up anything changed by the other equaliser
    std::function<void()> _sync;
};

} // namespace hl2::gui
