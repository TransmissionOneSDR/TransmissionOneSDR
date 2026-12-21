#include "oc_led_strip_widget.hpp"

#include <QPainter>

namespace hl2::gui {

namespace {
constexpr int kPinCount = 7;
constexpr int kPitchPx = 16;
constexpr int kRectWidthPx = 15;
} // namespace

OcLedStripWidget::OcLedStripWidget(QWidget* parent) : QWidget(parent) {
    setFixedSize(kPinCount * kPitchPx, 20);
}

void OcLedStripWidget::SetState(uint8_t bits, bool tx) {
    if (bits == _bits && tx == _tx) return;
    _bits = bits;
    _tx = tx;
    update();
}

void OcLedStripWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    for (int pin = 0; pin < kPinCount; pin++) {
        const QRect rect(pin * kPitchPx, 0, kRectWidthPx, height() - 1);
        const bool on = (_bits & (1 << pin)) != 0;
        // Same convention as a known-good reference implementation's own ucOCLedStrip.cs: gray = off,
        // orange-red = on-during-TX, green-yellow = on-during-RX.
        QColor fill = Qt::gray;
        if (on) fill = _tx ? QColor(255, 69, 0) : QColor(173, 255, 47);
        painter.fillRect(rect, fill);
        painter.setPen(Qt::black);
        painter.drawRect(rect);
    }
}

} // namespace hl2::gui
