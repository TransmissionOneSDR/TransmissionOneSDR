#pragma once

#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QWidget>

#include <atomic>
#include <utility>
#include <vector>

#include <QString>

#include "hl2/wdsp/puresignal_control.hpp"

namespace hl2::gui {

/// The current PureSignal indicator state, shared by every badge on screen (the TX meters and the HUD item): MainWindow::PureSignalTick sets it,
/// the badges read it. GUI thread only.
inline hl2::wdsp::PsIndicator& SharedPsIndicator() {
    static hl2::wdsp::PsIndicator state = hl2::wdsp::PsIndicator::Off;
    return state;
}

/// What the PureSignal HUD draws (2026-12-09): the feedback level and the correction state, the transmit attenuation, the calibrations so far and
/// each band with whether a correction is remembered. MainWindow::PureSignalTick fills it; GUI thread only.
struct SharedPsDetails {
    bool on = false;
    bool transmitting = false;
    int level = 0;
    bool applied = false;
    bool paused = false;
    int attenuationDb = 0;
    int calibrations = 0;
    std::vector<std::pair<QString, bool>> bands;
    int currentBand = 0;
};
inline SharedPsDetails& SharedPsDetailsRef() {
    static SharedPsDetails details;
    return details;
}

// Small PureSignal state badge shown on the TX meters (2026-11-08, user request): a transfer-curve glyph (the amplifier's bend and the straight
// line PureSignal restores) plus a short text, coloured by state. Paint only; the state comes from MainWindow::PureSignalTick.
class PsBadge : public QWidget {
public:
    explicit PsBadge(QWidget* parent) : QWidget(parent) {
        setMinimumHeight(30);
        setMaximumHeight(34);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto* pulse = new QTimer(this);
        pulse->setInterval(450);
        connect_pulse(pulse);
        pulse->start();
        SetState(hl2::wdsp::PsIndicator::Off);
    }
    void SetState(hl2::wdsp::PsIndicator state) {
        if (state == _state && !toolTip().isEmpty()) return;
        _state = state;
        setToolTip(QString::fromUtf8(hl2::wdsp::IndicatorExplanation(state)));
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        using hl2::wdsp::PsIndicator;
        QColor colour;
        switch (_state) {
            case PsIndicator::Off: colour = QColor(110, 116, 128); break;
            case PsIndicator::Ready: colour = QColor(110, 160, 220); break;
            case PsIndicator::Learning: colour = QColor(240, 180, 40); break;
            case PsIndicator::Working: colour = QColor(70, 220, 120); break;
            case PsIndicator::NeedsAdjust: colour = QColor(230, 220, 70); break;
            case PsIndicator::Overdrive: colour = QColor(240, 70, 70); break;
            case PsIndicator::Paused: colour = QColor(160, 120, 240); break;
        }
        const bool pulsing = (_state == PsIndicator::Learning || _state == PsIndicator::Overdrive) && _pulseOn;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF pill = QRectF(rect()).adjusted(1, 1, -1, -1);
        QColor fill = colour;
        fill.setAlpha(_state == PsIndicator::Off ? 28 : (pulsing ? 70 : 46));
        p.setPen(QPen(colour, 1.4));
        p.setBrush(fill);
        p.drawRoundedRect(pill, pill.height() / 2.0, pill.height() / 2.0);
        // glyph: the amplifier's curve (bends away from the line) and the straight line, in a small square
        const double s = pill.height() - 10.0;
        const QRectF box(pill.left() + 9.0, pill.top() + 5.0, s, s);
        p.setPen(QPen(colour, 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawLine(box.bottomLeft(), box.bottomRight());
        p.drawLine(box.bottomLeft(), box.topLeft());
        QPainterPath curve;
        curve.moveTo(box.bottomLeft());
        curve.cubicTo(QPointF(box.left() + s * 0.55, box.bottom() - s * 0.75), QPointF(box.left() + s * 0.8, box.top() + s * 0.05), box.topRight());
        p.setPen(QPen(colour, 1.6, _state == PsIndicator::Working ? Qt::DashLine : Qt::SolidLine));
        p.drawPath(curve);
        if (_state == PsIndicator::Working || _state == PsIndicator::NeedsAdjust) {   // the restored straight line
            p.setPen(QPen(colour, 2.0));
            p.drawLine(box.bottomLeft(), box.topRight());
        }
        // text
        QFont f = font();
        f.setBold(false);
        p.setFont(f);
        p.setPen(_state == PsIndicator::Off ? QColor(150, 156, 168) : colour.lighter(130));
        const QRectF textRect(box.right() + 10.0, pill.top(), pill.right() - box.right() - 16.0, pill.height());
        p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, QString::fromUtf8(hl2::wdsp::IndicatorText(_state)));
        // overlay marks on the right
        const QPointF m(pill.right() - 14.0, pill.center().y());
        p.setPen(QPen(colour, 2.2, Qt::SolidLine, Qt::RoundCap));
        if (_state == PsIndicator::Working) {   // check mark
            p.drawLine(QPointF(m.x() - 6, m.y()), QPointF(m.x() - 2, m.y() + 4));
            p.drawLine(QPointF(m.x() - 2, m.y() + 4), QPointF(m.x() + 6, m.y() - 5));
        } else if (_state == PsIndicator::Overdrive) {   // exclamation mark
            p.drawLine(QPointF(m.x(), m.y() - 6), QPointF(m.x(), m.y() + 1));
            p.drawPoint(QPointF(m.x(), m.y() + 6));
        } else if (_state == PsIndicator::Paused) {   // pause bars
            p.drawLine(QPointF(m.x() - 3, m.y() - 5), QPointF(m.x() - 3, m.y() + 5));
            p.drawLine(QPointF(m.x() + 3, m.y() - 5), QPointF(m.x() + 3, m.y() + 5));
        }
    }

private:
    void connect_pulse(QTimer* t) {
        QObject::connect(t, &QTimer::timeout, this, [this] {
            _pulseOn = !_pulseOn;
            if (_state == hl2::wdsp::PsIndicator::Learning || _state == hl2::wdsp::PsIndicator::Overdrive) update();
        });
    }
    hl2::wdsp::PsIndicator _state = hl2::wdsp::PsIndicator::Off;
    bool _pulseOn = false;
};


} // namespace hl2::gui
