#include "ps_amp_view.hpp"

#include <algorithm>
#include <cmath>

#include <QPainter>
#include <QPainterPath>

namespace hl2::gui {

namespace {
const QColor kMeasuredGain(80, 150, 255);
const QColor kMeasuredPhase(235, 215, 60);
const QColor kGainCurve(255, 80, 70);
const QColor kPhaseCurve(80, 220, 110);
const QColor kGrid(34, 37, 45);
const QColor kText(200, 202, 208);
} // namespace

PsAmpView::PsAmpView(QWidget* parent) : QWidget(parent) {
    setMinimumSize(300, 220);
    Clear("Switch PureSignal on and transmit to see the amplifier's curves here.");
}

void PsAmpView::SetData(hl2::wdsp::TxChannel::PureSignalDisplay display) {
    if (display.level.empty()) return;
    _data = std::move(display);
    _message.clear();
    update();
}

void PsAmpView::Clear(const QString& message) {
    if (_data.level.empty() && message == _message) return;
    _data = {};
    _message = message;
    update();
}

void PsAmpView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(13, 14, 17));
    p.setPen(kText);
    const int line = p.fontMetrics().height();
    p.drawText(QRect(8, 4, width() - 16, line + 4), Qt::AlignLeft | Qt::AlignVCenter, "Amplifier curves (AmpView)");

    // Gain scale fitted to the correction curve; phase scale to the phase curve, with zero degrees in the middle.
    double gainLow = 0.9, gainHigh = 1.2, phaseSpan = 10.0;
    for (size_t i = 8; i < _data.gainCurve.size(); ++i) {   // the very bottom of the curve is not measured
        if (!std::isfinite(_data.gainCurve[i])) continue;
        gainLow = std::min(gainLow, _data.gainCurve[i] - 0.05);
        gainHigh = std::max(gainHigh, _data.gainCurve[i] + 0.1);
    }
    for (double degrees : _data.phaseCurveDeg) {
        if (std::isfinite(degrees)) phaseSpan = std::max(phaseSpan, std::abs(degrees) * 1.3);
    }
    gainLow = std::clamp(gainLow, 0.0, 0.9);
    gainHigh = std::clamp(gainHigh, 1.2, 4.0);
    phaseSpan = std::min(phaseSpan, 180.0);

    const double left = std::max(48, p.fontMetrics().horizontalAdvance("-188.8 ") + 8), right = width() - 10;
    const double top = line + 10, bottom = height() - line - 6;
    const double half = std::max(line + 40.0, (bottom - top) / 2.0);
    const QRectF gainPlot(left, top + line + 4, std::max(1.0, right - left), std::max(1.0, half - line - 10));
    const QRectF phasePlot(left, top + half + line + 4, gainPlot.width(), gainPlot.height());
    const auto xAt = [&gainPlot](double level) { return gainPlot.left() + std::clamp(level, 0.0, 1.0) * gainPlot.width(); };
    const auto gainY = [&](double gain) { return gainPlot.bottom() - (gain - gainLow) / (gainHigh - gainLow) * gainPlot.height(); };
    const auto phaseY = [&](double degrees) { return phasePlot.center().y() - degrees / phaseSpan * phasePlot.height() / 2.0; };

    const auto frame = [&, line](const QRectF& plot, const QString& title, double low, double high, int decimals, const QString& unit) {
        p.setPen(kText);
        p.drawText(QRectF(plot.left(), plot.top() - line - 2, plot.width(), line + 1), Qt::AlignLeft | Qt::AlignVCenter, title);
        p.fillRect(plot, QColor(19, 21, 26));
        for (int i = 0; i <= 2; ++i) {
            const double y = plot.bottom() - i / 2.0 * plot.height();
            p.setPen(kGrid);
            p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            p.setPen(kText);
            p.drawText(QRectF(0, y - line / 2.0, plot.left() - 5, line), Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(low + i / 2.0 * (high - low), 'f', decimals) + unit);
        }
        for (int i = 1; i < 4; ++i) {
            p.setPen(kGrid);
            p.drawLine(QPointF(xAt(i / 4.0), plot.top()), QPointF(xAt(i / 4.0), plot.bottom()));
        }
    };
    frame(gainPlot, "Gain:  blue measured, red correction", gainLow, gainHigh, 2, {});
    frame(phasePlot, "Phase:  yellow measured, green correction", -phaseSpan, phaseSpan, 0, QString(QChar(0x00B0)));
    p.setPen(kText);
    const QRectF drive(gainPlot.left(), height() - line - 3, gainPlot.width(), line + 2);
    p.drawText(drive, Qt::AlignLeft | Qt::AlignVCenter, "Drive 0");
    p.drawText(drive, Qt::AlignHCenter | Qt::AlignVCenter, "0.5");
    p.drawText(drive, Qt::AlignRight | Qt::AlignVCenter, "Full");

    if (_data.level.empty()) {
        p.setPen(kText);
        p.drawText(gainPlot.adjusted(10, 0, -10, 0), Qt::AlignCenter | Qt::TextWordWrap, _message);   // inside the upper graph: across both it ran over the phase heading
        return;
    }

    const size_t count = std::min({_data.level.size(), _data.gain.size(), _data.phaseCos.size(), _data.phaseSin.size()});
    p.save();
    p.setClipRect(gainPlot);
    for (size_t i = 0; i < count; ++i) {
        if (std::isfinite(_data.level[i]) && std::isfinite(_data.gain[i])) p.fillRect(QRectF(xAt(_data.level[i]) - 1, gainY(_data.gain[i]) - 1, 2, 2), kMeasuredGain);
    }
    p.setClipRect(phasePlot);
    for (size_t i = 0; i < count; ++i) {
        double degrees = std::atan2(_data.phaseSin[i], _data.phaseCos[i]) * 180.0 / 3.14159265358979323846 - _data.phaseReferenceDeg;
        degrees = std::remainder(degrees, 360.0);
        if (std::isfinite(degrees) && std::isfinite(_data.level[i])) p.fillRect(QRectF(xAt(_data.level[i]) - 1, phaseY(degrees) - 1, 2, 2), kMeasuredPhase);
    }
    p.setRenderHint(QPainter::Antialiasing);
    const auto curve = [&p, &xAt](const QRectF& plot, const std::vector<double>& levels, const std::vector<double>& values, const auto& yAt, const QColor& color) {
        QPainterPath path;
        bool started = false;
        for (size_t i = 0; i < std::min(levels.size(), values.size()); ++i) {
            if (!std::isfinite(values[i])) continue;
            const QPointF point(xAt(levels[i]), yAt(values[i]));
            if (started) path.lineTo(point);
            else path.moveTo(point);
            started = true;
        }
        p.setClipRect(plot);
        p.setPen(QPen(color, 2));
        p.drawPath(path);
    };
    curve(gainPlot, _data.gainCurveLevel, _data.gainCurve, gainY, kGainCurve);
    curve(phasePlot, _data.phaseCurveLevel, _data.phaseCurveDeg, phaseY, kPhaseCurve);
    p.restore();
}

} // namespace hl2::gui
