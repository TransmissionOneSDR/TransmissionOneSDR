#pragma once

#include <algorithm>
#include <cmath>

#include <QBrush>
#include <QColor>
#include <QGradient>
#include <QString>
#include <QPainter>
#include <QStyledItemDelegate>

#include "meter_widget.hpp"

// The "new decode / new spot just arrived" highlight shared by the Digital Decodes window and the DX Spots window (2026-10-05, user: new
// spots in a different colour that pulse as they are received). A fresh row is drawn in the accent colour with a background that pulses
// and fades away over kPulseMs, after which it settles to the normal look. The colours are the ones selected for the meters (the meters'
// gradient): each pulse sweeps from the low colour to the high colour of that gradient.
namespace hl2::gui {

constexpr qint64 kPulseMs = 7000;          // how long a new row stays highlighted
constexpr double kPulsePeriodMs = 900.0;   // length of one pulse

/// Fills `background`/`foreground` for a row that arrived `ageMs` ago, in the colours selected for the meters.
/// Returns false once the row has settled (the brushes are then left empty = default look).
inline QColor SampleMeterGradient(const QGradientStops& stops, double fraction) {
    if (stops.isEmpty()) return QColor("#e0a030");
    if (fraction <= stops.first().first) return stops.first().second;
    for (int i = 0; i + 1 < stops.size(); ++i) {
        const auto& a = stops[i];
        const auto& b = stops[i + 1];
        if (fraction > b.first) continue;
        const double t = b.first > a.first ? (fraction - a.first) / (b.first - a.first) : 0.0;
        return QColor::fromRgbF(a.second.redF() + t * (b.second.redF() - a.second.redF()),
                                a.second.greenF() + t * (b.second.greenF() - a.second.greenF()),
                                a.second.blueF() + t * (b.second.blueF() - a.second.blueF()));
    }
    return stops.last().second;
}

inline bool PulseBrushes(qint64 ageMs, QBrush& background, QBrush& foreground) {
    background = QBrush();
    foreground = QBrush();
    if (ageMs < 0 || ageMs > kPulseMs) return false;
    const double fade = 1.0 - static_cast<double>(ageMs) / static_cast<double>(kPulseMs);
    const double pulse = 0.5 + 0.5 * std::sin(2.0 * 3.14159265358979 * static_cast<double>(ageMs) / kPulsePeriodMs);
    const double strength = fade * (0.35 + 0.65 * pulse);
    const QGradientStops stops = MeterWidget::CurrentMeterGradient(1000).stops();
    QColor tint = SampleMeterGradient(stops, pulse); // each pulse sweeps low colour -> high colour
    tint.setAlphaF(std::clamp(strength * 0.8, 0.0, 1.0));
    background = QBrush(tint);
    foreground = QBrush(SampleMeterGradient(stops, 1.0).lighter(130));
    return true;
}

// Paints a row's own background brush itself. With the Floating Panel Background on, the style sheet makes table items transparent, which
// also hides a background set on the item - so without this the pulse cannot be seen.
class PulseRowDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const QBrush background = qvariant_cast<QBrush>(index.data(Qt::BackgroundRole));
        if (background.style() != Qt::NoBrush) painter->fillRect(option.rect, background);
        QStyledItemDelegate::paint(painter, option, index);
    }

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        option->backgroundBrush = QBrush();   // already painted above: not a second time
    }
};

} // namespace hl2::gui
