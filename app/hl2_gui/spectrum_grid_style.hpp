#pragma once

#include <QApplication>
#include <QColor>
#include <QVariant>

#include <algorithm>

namespace hl2::gui {

/// Spectrum grid line color + opacity (Settings > Display), shared by the QPainter, OpenGL and QRhi spectrum renderers
/// so RX1/RX2 and every renderer draw the same grid. Live qApp properties "SpectrumGridColor" (#rrggbb) and
/// "SpectrumGridOpacity" (0..100); the defaults (grey #666666 at 30%) are what the renderers hardcoded before.
inline QColor SpectrumGridLineColor() {
    QColor c(qApp->property("SpectrumGridColor").toString());
    if (!c.isValid()) c = QColor(0x66, 0x66, 0x66);
    int opacity = 30;
    const QVariant v = qApp->property("SpectrumGridOpacity");
    if (v.isValid()) opacity = std::clamp(v.toInt(), 0, 100);
    c.setAlphaF(opacity / 100.0);
    return c;
}

/// RX passband ("bandwidth bar") color and opacity for one receiver. RX2 has its own settings (Settings > Display: RX2
/// Bandwidth Bar Color / Opacity, qApp properties "Rx2FilterBarColor" / "Rx2FilterOpacity"), and so, since 2026-09-26, does RX1's
/// opacity ("Rx1FilterOpacity"). Until the user sets them the opacity follows: RX2 -> RX1's own -> the TX bar's "TxFilterOpacity", so
/// nothing changes by default.
inline QColor RxBandwidthBarColor(bool rx2) {
    QColor c;
    if (rx2) c = QColor(qApp->property("Rx2FilterBarColor").toString());
    if (!c.isValid()) c = QColor(qApp->property("RxFilterBarColor").toString());
    return c.isValid() ? c : QColor(0x3a, 0xd7, 0xd0);
}

inline int RxBandwidthBarOpacityPercent(bool rx2) {
    QVariant v;
    if (rx2) v = qApp->property("Rx2FilterOpacity");
    if (!v.isValid()) v = qApp->property("Rx1FilterOpacity");
    if (!v.isValid()) v = qApp->property("TxFilterOpacity");
    return v.isValid() ? std::clamp(v.toInt(), 0, 100) : 16;
}

} // namespace hl2::gui
