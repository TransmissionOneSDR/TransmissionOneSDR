#include "ps_graphs.hpp"

#include <algorithm>

#include <QActionGroup>
#include <QContextMenuEvent>
#include <QEvent>
#include <QMenu>
#include <QPainter>
#include <QSettings>

#include "hl2/wdsp/puresignal_control.hpp"

namespace hl2::gui {

namespace {
const QColor kPanel(13, 14, 17);
const QColor kTrack(22, 24, 29);
const QColor kText(240, 239, 236);
const QColor kDim(168, 171, 179);
const QColor kGood(74, 222, 128);
const QColor kHeld(125, 129, 140);
const QColor kWarn(240, 150, 74);
const QColor kBad(240, 110, 100);
constexpr int kScale = 256;   // the feedback value's range
} // namespace

PsFeedbackMeter::PsFeedbackMeter(QWidget* parent) : QWidget(parent) {
    _look = std::clamp(QSettings().value("puresignal/look", 0).toInt(), 0, 3);
    setToolTip("The PureSignal feedback level and what the correction is doing. Right-click to choose the look: bar, health card (with the bands whose correction is remembered), gauge, or before and after (needs a trace held with PureSignal off).");
    ApplyHeight();
}

int PsFeedbackMeter::BarTop() const { return fontMetrics().height() + 10; }

void PsFeedbackMeter::changeEvent(QEvent* event) {
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
        if (_hud) setFixedHeight(HudHeight()); else ApplyHeight();
    }
    QWidget::changeEvent(event);
}

void PsFeedbackMeter::SetState(bool on, bool transmitting, int level, bool applied, bool paused) {
    if (on == _on && transmitting == _transmitting && level == _level && applied == _applied && paused == _paused) return;
    _on = on;
    _transmitting = transmitting;
    _level = level;
    _applied = applied;
    _paused = paused;
    update();
}

void PsFeedbackMeter::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!_hud) p.fillRect(rect(), kPanel);
    if (_look != 0) {
        PaintLook(p);
        return;
    }
    const int line = fontMetrics().height();
    const bool reading = _on && _transmitting;
    const auto zone = hl2::wdsp::ClassifyFeedback(_level);
    const QString value = !_on ? QString("PureSignal is off")
                          : !_transmitting ? QString("waiting for transmit")
                                           : QString("%1, %2").arg(_level).arg(hl2::wdsp::FeedbackZoneName(zone));
    p.setPen(kDim);
    const int labelWidth = p.fontMetrics().horizontalAdvance("Feedback level  ");
    p.drawText(QRect(8, 2, labelWidth, line + 4), Qt::AlignLeft | Qt::AlignVCenter, "Feedback level");
    p.setPen(reading ? (zone == hl2::wdsp::FeedbackZone::Good ? kGood : zone == hl2::wdsp::FeedbackZone::Hot ? kBad : kWarn) : kText);
    p.drawText(QRect(8 + labelWidth, 2, width() / 2, line + 4), Qt::AlignLeft | Qt::AlignVCenter, value);

    const QString correction = !_on ? QString() : _paused ? QString("Correction paused") : _applied ? QString("Correction applied") : QString("Correction not applied yet");
    p.setPen(_applied && !_paused ? kGood : kWarn);
    p.drawText(QRect(width() / 2, 2, width() / 2 - 8, line + 4), Qt::AlignRight | Qt::AlignVCenter, correction);

    const double left = 8, span = std::max(1, width() - 16);
    const auto at = [left, span](double v) { return left + std::clamp(v, 0.0, static_cast<double>(kScale)) / kScale * span; };
    struct Zone { int from, to; QColor colour; const char* name; };
    const Zone zones[] = {{0, hl2::wdsp::kFeedbackLowBelow, QColor(90, 74, 32), "Low"},
                          {hl2::wdsp::kFeedbackLowBelow, hl2::wdsp::kFeedbackHotAbove + 1, QColor(31, 90, 56), "Good"},
                          {hl2::wdsp::kFeedbackHotAbove + 1, kScale, QColor(94, 38, 38), "Too high"}};
    for (const Zone& z : zones) {
        const QRectF bar(at(z.from) + 1, BarTop(), at(z.to) - at(z.from) - 2, 10);
        p.setPen(Qt::NoPen);
        p.setBrush(z.colour);
        p.drawRoundedRect(bar, 3, 3);
        p.setPen(kDim);
        p.drawText(QRectF(bar.left(), bar.bottom() + 3, bar.width(), line + 2), Qt::AlignCenter, z.name);
    }
    if (reading && _level > 0) {
        p.setPen(Qt::NoPen);
        p.setBrush(kText);
        p.drawRoundedRect(QRectF(at(_level) - 2, BarTop() - 4, 4, 18), 2, 2);
    }
}

// ---- the drawn looks of the meter (2026-12-09): health card, gauge, before and after ----

namespace {
QColor ZoneColor(hl2::wdsp::FeedbackZone zone) {
    return zone == hl2::wdsp::FeedbackZone::Good ? kGood : zone == hl2::wdsp::FeedbackZone::Hot ? kBad : kWarn;
}
} // namespace

int PsFeedbackMeter::HudHeight() const {
    const int h = fontMetrics().height();
    switch (_look) {
        case 1: return 6 * h + 40;
        case 2: return 9 * h + 44;
        case 3: return 11 * h + 44;
        default: return 2 * h + 30;
    }
}

void PsFeedbackMeter::ApplyHeight() { setFixedHeight(HudHeight()); }

bool PsFeedbackMeter::SyncLook() {
    const int saved = std::clamp(QSettings().value("puresignal/look", 0).toInt(), 0, 3);
    if (saved == _look) return false;
    _look = saved;
    if (_hud) setFixedHeight(HudHeight()); else ApplyHeight();
    update();
    return true;
}

void PsFeedbackMeter::SetLook(int look) {
    look = std::clamp(look, 0, 3);
    if (look == _look) return;
    _look = look;
    QSettings().setValue("puresignal/look", look);
    ApplyHeight();
    update();
}

void PsFeedbackMeter::SetDetails(int attenuationDb, int calibrations, const std::vector<std::pair<QString, bool>>& bands, int currentBand) {
    if (attenuationDb == _attDb && calibrations == _calibrations && bands == _bands && currentBand == _currentBand) return;
    _attDb = attenuationDb;
    _calibrations = calibrations;
    _bands = bands;
    _currentBand = currentBand;
    if (_look != 0) update();
}

void PsFeedbackMeter::SetReports(const hl2::wdsp::ToneReport& now, const hl2::wdsp::ToneReport& held, bool comparable) {
    _now = now;
    _held = held;
    _comparable = comparable && now.valid && held.valid;
    if (_look == 3) update();
}

void PsFeedbackMeter::contextMenuEvent(QContextMenuEvent* event) {
    if (_hud) {   // on a HUD the right click belongs to the HUD's own menu
        event->ignore();
        return;
    }
    QMenu menu(this);
    QMenu* sub = menu.addMenu("PureSignal meter look");
    auto* group = new QActionGroup(sub);
    const char* names[] = {"Bar (classic)", "Health card", "Gauge", "Before and after"};
    for (int i = 0; i < 4; ++i) {
        QAction* a = sub->addAction(names[i], this, [this, i] { SetLook(i); });
        a->setCheckable(true);
        a->setChecked(i == _look);
        group->addAction(a);
    }
    menu.exec(event->globalPos());
}

// The three zones as a bar with a marker, inside `area`.
void PsFeedbackMeter::PaintScale(QPainter& p, const QRectF& area) const {
    const bool reading = _on && _transmitting;
    const auto at = [&](double v) { return area.left() + std::clamp(v, 0.0, static_cast<double>(kScale)) / kScale * area.width(); };
    struct Zone { int from, to; QColor colour; const char* name; };
    const Zone zones[] = {{0, hl2::wdsp::kFeedbackLowBelow, QColor(90, 74, 32), "Low"},
                          {hl2::wdsp::kFeedbackLowBelow, hl2::wdsp::kFeedbackHotAbove + 1, QColor(31, 90, 56), "Good"},
                          {hl2::wdsp::kFeedbackHotAbove + 1, kScale, QColor(94, 38, 38), "Too high"}};
    for (const Zone& z : zones) {
        const QRectF bar(at(z.from) + 1, area.top(), at(z.to) - at(z.from) - 2, 10);
        p.setPen(Qt::NoPen);
        p.setBrush(z.colour);
        p.drawRoundedRect(bar, 3, 3);
        p.setPen(kDim);
        p.drawText(QRectF(bar.left(), bar.bottom() + 2, bar.width(), fontMetrics().height() + 2), Qt::AlignCenter, z.name);
    }
    if (reading && _level > 0) {
        p.setPen(Qt::NoPen);
        p.setBrush(kText);
        p.drawRoundedRect(QRectF(at(_level) - 2, area.top() - 4, 4, 18), 2, 2);
    }
}

void PsFeedbackMeter::PaintLook(QPainter& p) const {
    const int h = fontMetrics().height();
    const bool reading = _on && _transmitting;
    const auto zone = hl2::wdsp::ClassifyFeedback(_level);
    const QColor lamp = !_on ? kHeld : _paused ? kWarn : _applied ? kGood : kWarn;
    const QString status = !_on ? QString("PureSignal is off") : _paused ? QString("Correction paused") : _applied ? QString("Correction applied") : QString("Correction not applied yet");
    const QString zoneName = reading ? QString::fromLatin1(hl2::wdsp::FeedbackZoneName(zone)) : (_on ? QString("waiting for transmit") : QString());
    const QColor levelColor = reading ? ZoneColor(zone) : kText;
    QFont big = font();
    big.setPointSizeF(font().pointSizeF() * 2.4);
    big.setBold(true);

    if (_look == 1) {   // health card
        const double half = width() * 0.5;
        p.setPen(Qt::NoPen);
        p.setBrush(lamp);
        p.drawEllipse(QRectF(12, 12 + h * 0.1, h * 0.8, h * 0.8));
        p.setPen(lamp);
        p.drawText(QRectF(12 + h, 10, half - h - 16, h + 4), Qt::AlignLeft | Qt::AlignVCenter, status);
        p.setFont(big);
        p.setPen(levelColor);
        const int bigH = QFontMetrics(big).height();
        p.drawText(QRectF(12, h + 14, half - 20, bigH), Qt::AlignLeft | Qt::AlignVCenter, reading ? QString::number(_level) : QString("--"));
        p.setFont(font());
        p.setPen(kDim);
        p.drawText(QRectF(12, h + 14 + bigH, half - 20, h + 2), Qt::AlignLeft | Qt::AlignVCenter, reading ? QString("feedback level, %1").arg(zoneName) : QString("feedback level: %1").arg(zoneName));
        PaintScale(p, QRectF(12, height() - h - 26, half - 24, 10));
        // right: the numbers, and the bands whose correction is remembered
        const double x = half + 8, w = width() - x - 12;
        p.setPen(kDim);
        p.drawText(QRectF(x, 10, w, h + 2), Qt::AlignLeft | Qt::AlignVCenter, QString("Attenuation %1 dB   Calibrations %2").arg(_attDb).arg(_calibrations));
        p.drawText(QRectF(x, 12 + h, w, h + 2), Qt::AlignLeft | Qt::AlignVCenter, "Remembered per band");
        double cx = x, cy = 16 + 2 * h;
        int shown = 0;
        for (const auto& [name, kept] : _bands) {
            const double cw = fontMetrics().horizontalAdvance(name) + 14;
            if (cx + cw > x + w && cx > x) { cx = x; cy += h + 8; }
            if (cy + h + 2 > height() - 4) {   // no room for another row: say how many are not shown
                p.setPen(kDim);
                p.drawText(QRectF(x, height() - h - 6, w, h + 2), Qt::AlignRight | Qt::AlignVCenter, QString("+ %1 more").arg(static_cast<int>(_bands.size()) - shown));
                break;
            }
            ++shown;
            const QRectF chip(cx, cy, cw, h + 2);
            p.setPen(QPen(kept ? kGood : kHeld, 1));
            p.setBrush(kept ? QBrush(QColor(31, 90, 56)) : QBrush(Qt::NoBrush));   // (a bare Qt::NoBrush in the ?: turned into black)
            p.drawRoundedRect(chip, 5, 5);
            p.setPen(kept ? kText : kDim);
            p.drawText(chip, Qt::AlignCenter, name);
            cx += cw + 6;
        }
        return;
    }
    if (_look == 2) {   // gauge
        const QPointF pivot(width() * 0.5, height() - 2.0 * h - 6);
        const double radius = std::min({width() * 0.3, pivot.y() - 10.0, width() * 0.5 - 20.0});
        const QRectF box(pivot.x() - radius, pivot.y() - radius, 2 * radius, 2 * radius);
        struct Zone { int from, to; QColor colour; };
        const Zone zones[] = {{0, hl2::wdsp::kFeedbackLowBelow, QColor(150, 120, 50)},
                              {hl2::wdsp::kFeedbackLowBelow, hl2::wdsp::kFeedbackHotAbove + 1, QColor(40, 150, 90)},
                              {hl2::wdsp::kFeedbackHotAbove + 1, kScale, QColor(170, 60, 60)}};
        for (const Zone& z : zones) {
            p.setPen(QPen(z.colour, 12, Qt::SolidLine, Qt::FlatCap));
            p.setBrush(Qt::NoBrush);
            p.drawArc(box, static_cast<int>((180.0 - 180.0 * z.from / kScale) * 16), static_cast<int>(-180.0 * (z.to - z.from) / kScale * 16));
        }
        if (reading) {
            const double angle = (180.0 - 180.0 * std::clamp(_level, 0, kScale) / kScale) * 3.14159265358979 / 180.0;
            const QPointF tip(pivot.x() + radius * 0.88 * std::cos(angle), pivot.y() - radius * 0.88 * std::sin(angle));
            p.setPen(QPen(kText, 3, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(pivot, tip);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(kText);
        p.drawEllipse(pivot, 5, 5);
        p.setFont(big);
        p.setPen(levelColor);
        p.drawText(QRectF(pivot.x() - 90, pivot.y() + 4, 180, QFontMetrics(big).height()), Qt::AlignCenter, reading ? QString::number(_level) : QString("--"));
        p.setFont(font());
        p.setPen(lamp);
        p.drawText(QRectF(12, 8, width() * 0.3, h + 2), Qt::AlignLeft | Qt::AlignVCenter, status);
        p.setPen(kDim);
        p.drawText(QRectF(12, 10 + h, width() * 0.3, h + 2), Qt::AlignLeft | Qt::AlignVCenter, QString("Attenuation %1 dB").arg(_attDb));
        p.drawText(QRectF(12, 12 + 2 * h, width() * 0.3, h + 2), Qt::AlignLeft | Qt::AlignVCenter, QString("Calibrations %1").arg(_calibrations));
        p.setPen(levelColor);
        p.drawText(QRectF(width() * 0.7, 8, width() * 0.3 - 12, h + 2), Qt::AlignRight | Qt::AlignVCenter, zoneName);
        return;
    }
    // before and after
    p.setPen(lamp);
    p.drawText(QRectF(12, 6, width() * 0.5, h + 2), Qt::AlignLeft | Qt::AlignVCenter, status);
    p.setPen(reading ? levelColor : kDim);
    p.drawText(QRectF(width() * 0.5, 6, width() * 0.5 - 12, h + 2), Qt::AlignRight | Qt::AlignVCenter, reading ? QString("feedback %1, %2").arg(_level).arg(zoneName) : zoneName);
    if (!_now.valid) {
        p.setPen(kDim);
        p.drawText(QRectF(12, h + 14, width() - 24, height() - h - 20), Qt::AlignCenter | Qt::TextWordWrap, "Keep 2-tone running with PureSignal on to measure the distortion.");
        return;
    }
    if (!_comparable) {
        p.setPen(kDim);
        p.drawText(QRectF(12, h + 14, width() - 24, height() - h - 20), Qt::AlignCenter | Qt::TextWordWrap,
                   "Hold a trace with PureSignal off (Hold in the spectrum view), then switch it on: the two are compared here.");
        return;
    }
    struct Order { const char* name; double now, held; };
    const Order orders[] = {{"3rd order", _now.WorstImd3Dbc(), _held.WorstImd3Dbc()},
                            {"5th order", _now.WorstImd5Dbc(), _held.WorstImd5Dbc()},
                            {"7th order", _now.WorstImd7Dbc(), _held.WorstImd7Dbc()}};
    const int tag = fontMetrics().horizontalAdvance("7th order  "), value = fontMetrics().horizontalAdvance("-188 dBc   better by 88 dB");
    const double track = std::max(40, width() - 24 - tag - value);
    double y = 12 + h * 1.5;
    for (const Order& o : orders) {
        p.setPen(kDim);
        p.drawText(QRectF(12, y, tag, 2 * h + 4), Qt::AlignLeft | Qt::AlignVCenter, o.name);
        const auto bar = [&](double yy, double dbc, const QColor& colour) {
            const QRectF back(12 + tag, yy, track, 9);
            p.setPen(Qt::NoPen);
            p.setBrush(kTrack);
            p.drawRoundedRect(back, 4, 4);
            p.setBrush(colour);
            p.drawRoundedRect(QRectF(back.left(), back.top(), std::max(2.0, std::clamp((dbc + 80.0) / 60.0, 0.0, 1.0) * track), back.height()), 4, 4);
        };
        bar(y + 2, o.held, kHeld);
        bar(y + h + 4, o.now, kGood);
        const double better = o.held - o.now;
        p.setPen(kText);
        p.drawText(QRectF(width() - 12 - value, y, value, 2 * h + 4), Qt::AlignRight | Qt::AlignVCenter,
                   QString("%1 dBc   %2 by %3 dB").arg(o.now, 0, 'f', 0).arg(better >= 0 ? "better" : "worse").arg(std::abs(better), 0, 'f', 0));
        y += 2 * h + 10;
    }
    p.setPen(kDim);
    p.drawText(QRectF(12, y, width() - 24, h + 2), Qt::AlignLeft | Qt::AlignVCenter, "Grey bar: held with the correction off.   Green bar: now.   A shorter bar is less distortion.");
}

PsDistortionBars::PsDistortionBars(QWidget* parent) : QWidget(parent) {}

QSize PsDistortionBars::minimumSizeHint() const {
    const QFontMetrics fm = fontMetrics();
    // a heading, three orders of three text rows each, and two rows of note
    return {fm.horizontalAdvance("Held  ") + fm.horizontalAdvance("-188 dBc  ") + 140, 12 * (fm.height() + 3) + 40};
}

void PsDistortionBars::SetReports(const hl2::wdsp::ToneReport& now, const hl2::wdsp::ToneReport& held, bool comparable) {
    _now = now;
    _held = held;
    _comparable = comparable && now.valid && held.valid;
    update();
}

void PsDistortionBars::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), kPanel);
    const int line = fontMetrics().height();
    p.setPen(kText);
    p.drawText(QRect(8, 4, width() - 16, line + 4), Qt::AlignLeft | Qt::AlignVCenter, "Distortion, below the tones");
    if (!_now.valid) {
        p.setPen(kDim);
        p.drawText(rect().adjusted(12, line + 12, -12, -12), Qt::AlignCenter | Qt::TextWordWrap, "Keep 2-tone running with PureSignal on to measure it.");
        return;
    }
    struct Order { const char* name; double now, held; };
    const Order orders[] = {{"3rd order (worst side)", _now.WorstImd3Dbc(), _held.WorstImd3Dbc()},
                            {"5th order (worst side)", _now.WorstImd5Dbc(), _held.WorstImd5Dbc()},
                            {"7th order (worst side)", _now.WorstImd7Dbc(), _held.WorstImd7Dbc()}};
    const int tagWidth = fontMetrics().horizontalAdvance("Held  "), valueWidth = fontMetrics().horizontalAdvance("-188 dBc");
    const double track = std::max(20, width() - 16 - tagWidth - valueWidth);
    int y = line + 12;
    const auto bar = [&](const char* tag, double dbc, const QColor& colour) {
        p.setPen(kDim);
        p.drawText(QRect(8, y, tagWidth, line), Qt::AlignLeft | Qt::AlignVCenter, tag);
        const QRectF back(8 + tagWidth, y + (line - 9) / 2.0, track, 9);
        p.setPen(Qt::NoPen);
        p.setBrush(kTrack);
        p.drawRoundedRect(back, 4, 4);
        p.setBrush(colour);
        // -80 dBc or cleaner is an empty bar, -20 dBc or worse a full one
        p.drawRoundedRect(QRectF(back.left(), back.top(), std::max(2.0, std::clamp((dbc + 80.0) / 60.0, 0.0, 1.0) * track), back.height()), 4, 4);
        p.setPen(kText);
        p.drawText(QRect(width() - 8 - valueWidth, y, valueWidth, line), Qt::AlignRight | Qt::AlignVCenter, QString("%1 dBc").arg(dbc, 0, 'f', 0));
        y += line + 2;
    };
    for (const Order& order : orders) {
        p.setPen(kDim);
        p.drawText(QRect(8, y, width() - 16, line), Qt::AlignLeft | Qt::AlignVCenter, order.name);
        y += line + 3;
        if (_comparable) bar("Held", order.held, kHeld);
        bar("Now", order.now, kGood);
        y += 8;
    }
    p.setPen(kDim);
    p.drawText(QRect(8, y, width() - 16, std::max(line, height() - y - 4)), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
               _comparable ? "A shorter bar means less distortion." : "A shorter bar means less distortion. Compare on / off adds the figures without correction.");
}

} // namespace hl2::gui
