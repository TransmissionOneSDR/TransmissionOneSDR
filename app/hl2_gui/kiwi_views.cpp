#include "kiwi_views.hpp"

#include "spectrum_widget.hpp"
#include "vfo_display.hpp"
#include "waterfall_widget.hpp"

#include <QMouseEvent>
#include <QSplitter>
#include <QVBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace hl2::gui {

namespace {
constexpr int GlideMs = 50;   // a row this often when the receiver is slower
constexpr float Ease = 0.2f;  // how far the drawn trace moves towards each new row
const QColor Accent(0x3a, 0xd7, 0xd0);
const QColor Back(0x0b, 0x10, 0x18);

// Each point shared with its neighbours, to take the grain out.
std::vector<float> Soften(const std::vector<float>& in) {
    std::vector<float> out(in.size());
    const auto last = static_cast<std::ptrdiff_t>(in.size()) - 1;
    for (std::ptrdiff_t i = 0; i <= last; ++i) {
        const auto at = [&](std::ptrdiff_t k) { return in[static_cast<size_t>(std::clamp<std::ptrdiff_t>(k, 0, last))]; };
        out[static_cast<size_t>(i)] = (at(i - 2) + 2.0f * at(i - 1) + 3.0f * at(i) + 2.0f * at(i + 1) + at(i + 2)) / 9.0f;
    }
    return out;
}

} // namespace

KiwiSpectrumView::KiwiSpectrumView(QWidget* parent) : QWidget(parent) {
    setMinimumSize(420, 260);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* split = new QSplitter(Qt::Vertical, this);
    _split = split;
    _spectrum = new SpectrumWidget(split);
    _waterfall = new WaterfallWidget(split);
    _waterfall->SetAutoLevelEnabled(true);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    split->setSizes({300, 200});
    layout->addWidget(split);
    for (QWidget* view : {static_cast<QWidget*>(_spectrum), static_cast<QWidget*>(_waterfall)}) {
        view->setToolTip("Click to tune. Wheel to tune in steps, Ctrl+wheel to zoom.");
        view->installEventFilter(this);
    }
    connect(_spectrum, &SpectrumWidget::TuneRequested, this, [this](double at) { emit TuneRequested(_low + at * (_high - _low)); });
    connect(&_glide, &QTimer::timeout, this, &KiwiSpectrumView::Glide);
}

void KiwiSpectrumView::SetReadout(QWidget* readout) {
    _readout = readout;
    _readout->setParent(this);
    _readout->show();
    PlaceReadout();
}

void KiwiSpectrumView::PlaceReadout() {
    if (!_readout) return;
    const QSize size = _readout->sizeHint();
    _readout->setGeometry((width() - size.width()) / 2, 4, size.width(), size.height());
    if (auto* digits = qobject_cast<VfoDisplayWidget*>(_readout)) digits->UpdateOverlayMask();
    _readout->raise();
}

void KiwiSpectrumView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    PlaceReadout();
}

// The wheel on either picture, and a click on the waterfall (the spectrum reports its own clicks).
bool KiwiSpectrumView::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::Wheel) {
        auto* wheel = static_cast<QWheelEvent*>(event);
        const int steps = wheel->angleDelta().y() > 0 ? 1 : wheel->angleDelta().y() < 0 ? -1 : 0;
        if (steps != 0 && (wheel->modifiers() & Qt::ControlModifier)) emit ZoomRequested(steps);
        else if (steps != 0) emit StepRequested(steps);
        return true;
    }
    if (watched == _waterfall && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease)) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() != Qt::LeftButton) return false;
        const QPoint at = mouse->position().toPoint();
        if (event->type() == QEvent::MouseButtonPress) {
            _pressX = at.x();
            _pressY = at.y();
        } else if (std::abs(at.x() - _pressX) < 4 && std::abs(at.y() - _pressY) < 4) {
            emit TuneRequested(_low + static_cast<double>(at.x()) / std::max(1, _waterfall->width()) * (_high - _low));
        }
    }
    return QWidget::eventFilter(watched, event);
}

void KiwiSpectrumView::SetPeakHold(bool on) { _spectrum->SetPeakHoldEnabled(on); }
void KiwiSpectrumView::SetNoiseFloorShown(bool on) { _spectrum->SetNoiseFloorEnabled(on); }
void KiwiSpectrumView::SetWaterfallAgc(bool on) { _waterfall->SetAutoLevelEnabled(on); }

void KiwiSpectrumView::SetLowerView(QWidget* view) {
    if (_lower && _lower != view) _lower->hide();
    _lower = view;
    if (view && view->parentWidget() != _split) _split->addWidget(view);
    _waterfall->setVisible(view == nullptr);
    if (view) view->show();
}

void KiwiSpectrumView::SetSpan(double lowKhz, double highKhz, bool keepPicture) {
    if (std::abs(lowKhz - _low) < 0.0005 && std::abs(highKhz - _high) < 0.0005) return;
    _low = lowKhz;
    _high = highKhz;
    if (!keepPicture) Clear();
    ShowTuned();
}

void KiwiSpectrumView::SetTuned(double khz, int lowHz, int highHz) {
    _tuned = khz;
    _passLow = lowHz;
    _passHigh = highHz;
    ShowTuned();
}

void KiwiSpectrumView::ShowTuned() {
    _spectrum->SetFrequencyRange(_low * 1000.0, _high * 1000.0, _tuned * 1000.0);
    _spectrum->SetRxFilterEdges(_passLow, _passHigh, true);
}

void KiwiSpectrumView::Clear() {
    _waterfall->Clear();
    _spectrum->SetPixels({});
    _trace.clear();
    _drawn.clear();
    _from.clear();
    _to.clear();
    _glide.stop();
    _sinceLine.invalidate();
    _lineMs = 0.0;
}

void KiwiSpectrumView::AddLine(const std::vector<float>& dbm) {
    const int width = static_cast<int>(dbm.size());
    if (width < 2 || width > 8192) return;
    std::vector<float> sorted = dbm;
    std::nth_element(sorted.begin(), sorted.begin() + width / 4, sorted.end());
    const double noise = sorted[static_cast<size_t>(width / 4)];
    _floor = _trace.empty() ? noise : _floor + 0.05 * (noise - _floor);

    const double gap = _sinceLine.isValid() ? static_cast<double>(_sinceLine.elapsed()) : 0.0;
    _sinceLine.start();
    if (gap > 0.0 && gap < 2000.0) _lineMs = _lineMs > 0.0 ? _lineMs + 0.2 * (gap - _lineMs) : gap;
    // Fast enough already, or nothing to blend from yet: show the line as it is.
    if (_lineMs <= GlideMs * 1.3 || _trace.size() != dbm.size()) {
        _glide.stop();
        PushRow(dbm);
        return;
    }
    _from = _trace;
    _to = dbm;
    if (!_glide.isActive()) _glide.start(GlideMs);
}

void KiwiSpectrumView::Glide() {
    // No new line for a while: the picture stops, rather than scroll on with nothing new.
    if (_to.empty() || _from.size() != _to.size() || _sinceLine.elapsed() > std::max(1000.0, _lineMs * 3.0)) {
        _glide.stop();
        return;
    }
    const float t = static_cast<float>(std::min(1.0, static_cast<double>(_sinceLine.elapsed()) / std::max(1.0, _lineMs)));
    std::vector<float> row(_to.size());
    for (size_t i = 0; i < row.size(); ++i) row[i] = _from[i] + (_to[i] - _from[i]) * t;
    PushRow(row);
}

void KiwiSpectrumView::PushRow(const std::vector<float>& dbm) {
    _trace = dbm;
    const std::vector<float> soft = Soften(dbm);
    if (_drawn.size() != soft.size()) _drawn = soft;
    else for (size_t i = 0; i < soft.size(); ++i) _drawn[i] += Ease * (soft[i] - _drawn[i]);
    const auto floor = static_cast<float>(_floor);
    _spectrum->SetDbRange(floor - 12.0f, floor + 68.0f);
    _spectrum->SetPixels(_drawn);
    _spectrum->SetNoiseFloorLevel(_floor);
    emit RowDrawn(soft, _floor);
    _waterfall->PushRow(soft);
}

KiwiSignalMeter::KiwiSignalMeter(QWidget* parent) : QWidget(parent) {
    setMinimumSize(260, 46);
    setToolTip("Signal strength at the receiver, in S points and dBm.");
}

void KiwiSignalMeter::SetDbm(double dbm) {
    _dbm = _live ? _dbm + (dbm > _dbm ? 0.6 : 0.15) * (dbm - _dbm) : dbm;
    _peak = std::max(_dbm, _peak - 0.25);
    _live = true;
    update();
}

void KiwiSignalMeter::Clear() {
    _live = false;
    _dbm = _peak = -127.0;
    update();
}

void KiwiSignalMeter::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const QRectF bar(2, 18, width() - 4, 12);
    // S1 to S9 take the first two thirds (6 dB a point), then up to 60 dB over S9.
    const auto at = [&](double dbm) {
        const double f = dbm <= -73.0 ? (dbm + 127.0) / 54.0 * 0.62 : 0.62 + (dbm + 73.0) / 60.0 * 0.38;
        return bar.left() + std::clamp(f, 0.0, 1.0) * bar.width();
    };
    p.fillRect(bar, Back);
    const double x = at(_dbm);
    p.fillRect(QRectF(bar.left(), bar.top(), std::min(x, at(-73.0)) - bar.left(), bar.height()), Accent);
    if (_dbm > -73.0) p.fillRect(QRectF(at(-73.0), bar.top(), x - at(-73.0), bar.height()), QColor(0xec, 0x48, 0x34));
    if (_live) p.fillRect(QRectF(at(_peak) - 1, bar.top(), 2, bar.height()), QColor(0xff, 0xd1, 0x66));

    QFont small = font();
    small.setPointSizeF(std::max(7.0, small.pointSizeF() - 1.5));
    p.setFont(small);
    p.setPen(palette().color(QPalette::WindowText));
    for (int s : {1, 3, 5, 7, 9}) p.drawText(QRectF(at(-127.0 + 6 * s) - 14, 0, 28, 16), Qt::AlignCenter, QString::number(s));
    for (int over : {20, 40, 60}) {
        const double px = std::min<double>(at(-73.0 + over), width() - 18);
        p.drawText(QRectF(px - 18, 0, 36, 16), Qt::AlignCenter, QString("+%1").arg(over));
    }
    QString text = "No signal";
    if (_live) {
        const QString s = _dbm > -73.0 ? QString("S9+%1").arg(static_cast<int>(std::lround(_dbm + 73.0)))
                                       : QString("S%1").arg(std::clamp(static_cast<int>(std::floor((_dbm + 127.0) / 6.0)), 0, 9));
        text = QString("%1   %2 dBm").arg(s).arg(static_cast<int>(std::lround(_dbm)));
    }
    p.drawText(QRectF(2, 31, width() - 4, 15), Qt::AlignRight | Qt::AlignVCenter, text);
}

} // namespace hl2::gui
