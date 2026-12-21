#include "eq_band_meter.hpp"

#include <QDoubleSpinBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <algorithm>

#include "theme.hpp"

namespace hl2::gui {

EqBandMeter::EqBandMeter(QWidget* parent) : QWidget(parent) { setCursor(Qt::SizeVerCursor); }

void EqBandMeter::SetSpin(QDoubleSpinBox* spin) {
  _spin = spin;
  if (spin) {
    // QWidget has no enabledChanged signal to hook for the disabled<->
    // enabled dim - repaints on every value change, plus whatever other
    // paint events Qt already fires (resize, tab switch), which is enough
    // for the disabled-until-connected dim (isEnabled() read fresh in
    // paintEvent) to catch up in practice without extra plumbing.
    connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this]() { UpdateTooltip(); update(); });
  }
  UpdateTooltip();
}

void EqBandMeter::SetGainFromY(double y) {
  if (!_spin || !_spin->isEnabled() || height() <= 0) return;
  const double minGain = _minGain;
  const double maxGain = _maxGain;
  const double gain = maxGain - std::clamp(y / height(), 0.0, 1.0) * (maxGain - minGain);
  _spin->setValue(std::clamp(gain, _spin->minimum(), _spin->maximum()));
}

void EqBandMeter::mousePressEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) SetGainFromY(event->position().y());
}

void EqBandMeter::mouseMoveEvent(QMouseEvent* event) {
  if (event->buttons() & Qt::LeftButton) SetGainFromY(event->position().y());
}

void EqBandMeter::UpdateTooltip() {
  // Tooltip text, 2026-09-18 - see SetFrequencyHz's own remarks. Rebuilt
  // (not just left static) on every value/band-index/frequency change so
  // it always reflects the real current gain, matching EqCurveWidget's
  // own live per-dot tooltip.
  if (_bandIndex < 0 || _freqHz <= 0.0) { setToolTip(QString()); return; }
  const double gain = _spin ? _spin->value() : 0.0;
  const QString freqText = _freqHz >= 1000
      ? QString("%1 kHz").arg(_freqHz / 1000.0, 0, 'f', _freqHz < 10000 ? 2 : 1)
      : QString("%1 Hz").arg(static_cast<int>(_freqHz));
  setToolTip(QString("Band %1 \xe2\x80\x94 %2\n%3%4 dB")
                 .arg(_bandIndex + 1)
                 .arg(freqText)
                 .arg(gain >= 0 ? "+" : "")
                 .arg(gain, 0, 'f', 1));
}

void EqBandMeter::paintEvent(QPaintEvent* /*event*/) {
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing);

  const double w = width();
  const double h = height();

  // "Dot & Track" - 2026-09-01, user picked this over a bipolar bar/fader
  // from a set of mocked-up options (see the eq_meter_options artifact from
  // that conversation). Deliberately the quietest of the set: a hairline
  // track and a single glowing dot, no fill, no card border - reads clean
  // even with ten of these side by side.
  const double trackX = w / 2.0;
  painter.setPen(QPen(QColor("#26282d"), 1));
  painter.drawLine(QPointF(trackX, 2.0), QPointF(trackX, h - 2.0));

  const double minGain = _minGain;
  const double maxGain = _maxGain;
  const double value = _spin ? std::clamp(_spin->value(), minGain, maxGain) : 0.0;
  const double zeroY = h - (0.0 - minGain) / (maxGain - minGain) * h;
  const double valueY = h - (value - minGain) / (maxGain - minGain) * h;

  // 0dB tick - a short crossbar on the track, so a flat/zero band still
  // reads as "here", not "empty".
  painter.setPen(QPen(QColor("#5b5e66"), 1));
  painter.drawLine(QPointF(trackX - 4.0, zeroY), QPointF(trackX + 4.0, zeroY));

  // Glowing dot at the current value - soft radial halo (a few translucent
  // rings) behind a solid center. Theme-aware, 2026-09-13 - was a
  // hardcoded RGB decomposition of the original Orange preset's own light
  // variant (#f0915c = 240,145,92); now derived from the live preset
  // instead. Per-band color, 2026-09-18 (see SetBandIndex's own remarks) -
  // falls back to the single app accent when no band index was set, so
  // this stays byte-for-byte the same everywhere it isn't opted in.
  const QColor dotLight = _bandIndex >= 0 ? EqBandLightColor(_bandIndex) : AccentLightColorFor(this);
  painter.setPen(Qt::NoPen);
  QColor glow = dotLight;
  glow.setAlpha(40);
  painter.setBrush(glow);
  painter.drawEllipse(QPointF(trackX, valueY), 7.0, 7.0);
  glow.setAlpha(90);
  painter.setBrush(glow);
  painter.drawEllipse(QPointF(trackX, valueY), 4.5, 4.5);
  painter.setBrush(dotLight);
  painter.drawEllipse(QPointF(trackX, valueY), 2.5, 2.5);
}

} // namespace hl2::gui
