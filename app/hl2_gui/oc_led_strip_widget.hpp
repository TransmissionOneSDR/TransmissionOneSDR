#pragma once

#include <cstdint>

#include <QWidget>

// OC Control "Hardware Pin State" LED strip, 2026-08-17 - direct port of
// a known-good reference implementation's own real ucOCLedStrip.cs (a known-good reference implementation), read
// directly rather than guessed: a dumb painter widget with exactly two
// properties (bits, tx) - it does not compute anything itself, it just
// echoes back whatever bitmask OcControlPanel's own real UpdateExtCtrl-
// equivalent logic just sent to the hardware. Same 7-rectangle layout,
// same color convention (gray = pin low, green = pin high during RX,
// orange-red = pin high during TX) as the real reference control.
namespace hl2::gui {

class OcLedStripWidget : public QWidget {
    Q_OBJECT

public:
    explicit OcLedStripWidget(QWidget* parent = nullptr);

    /// Updates which pins are shown lit (bit N = pin N+1) and whether the
    /// "lit" color should read as TX (orange-red) or RX (green-yellow) -
    /// matches ucOCLedStrip.cs's own Bits/TX properties exactly.
    void SetState(uint8_t bits, bool tx);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    uint8_t _bits = 0;
    bool _tx = false;
};

} // namespace hl2::gui
