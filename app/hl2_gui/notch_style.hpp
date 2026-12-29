#pragma once

// The manual notches' colours on the spectrum (Settings > Display; RX2 follows RX1 until set).

#include <algorithm>

#include <QApplication>
#include <QColor>
#include <QString>
#include <QVariant>

namespace hl2::gui {

struct NotchStyle {
    QColor edge;
    QColor fill;
    int fillAlpha = 102;
};

[[nodiscard]] inline NotchStyle ReadNotchStyle(bool rx2) {
    const auto prop = [rx2](const char* rx1Key, const char* rx2Key) {
        QVariant v;
        if (rx2) v = qApp->property(rx2Key);
        if (!v.isValid() || (v.typeId() == QMetaType::QString && v.toString().isEmpty())) v = qApp->property(rx1Key);
        return v;
    };
    NotchStyle style;
    style.edge = QColor(prop("NotchBarColor", "Rx2NotchBarColor").toString());
    if (!style.edge.isValid()) style.edge = QColor(255, 60, 60);
    style.fill = QColor(prop("NotchFillColor", "Rx2NotchFillColor").toString());
    if (!style.fill.isValid()) style.fill = style.edge;
    const QVariant opacity = prop("NotchFillOpacity", "Rx2NotchFillOpacity");
    const int percent = opacity.isValid() ? std::clamp(opacity.toInt(), 0, 100) : 40;
    style.fillAlpha = std::clamp(percent * 255 / 100, 0, 255);
    return style;
}

/// An active notch is a solid block: this goes under the fill colour so nothing of the signal shows through its width (user, 2026-11-28).
inline const QColor kNotchBlank(0, 0, 0, 255);

} // namespace hl2::gui
