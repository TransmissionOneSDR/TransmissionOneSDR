#include "eq_curve_widget.hpp"
#include "eq_response.hpp"

#include <QDoubleSpinBox>
#include <QEvent>
#include <QHelpEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QToolTip>
#include <algorithm>
#include <cmath>

#include "theme.hpp"

namespace hl2::gui {

namespace {
// Uniform Catmull-Rom through p1/p2, using p0/p3 as tangent-shaping
// neighbors - passes through every real band point exactly (u=0 -> p1,
// u=1 -> p2), same as the old linear interpolation did, but with a smooth
// curve between them instead of sharp corners. Real band gains (the
// numbers that actually get applied to the audio) are unchanged by this -
// only the cosmetic shape of the line connecting them.
double CatmullRom(double p0, double p1, double p2, double p3, double u) {
  double u2 = u * u;
  double u3 = u2 * u;
  return 0.5 * ((2.0 * p1) + (-p0 + p2) * u + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * u2 +
                (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * u3);
}
} // namespace

EqCurveWidget::EqCurveWidget(QWidget* parent) : QWidget(parent) {
  // Background/border painted directly in paintEvent (rounded card, gradient
  // fill) rather than via stylesheet, 2026-09-01 - user: "tx graphic eq and
  // rx eq can we have nice graphics for these as the current ones are not
  // pleasurable to look at". Gives full control over the rounded corners
  // and gradient that a plain QSS border/background-color can't.
  setAutoFillBackground(false);
  setMouseTracking(true); // so the cursor can change over a draggable band dot
}

void EqCurveWidget::SetFrequencies(const std::vector<double>& freqHz) {
  _freqHz = freqHz;
  if (!_freqHz.empty()) {
    // Pad half an octave below/above the outermost bands so their points
    // aren't drawn flush against the widget edge, while still guaranteeing
    // every band (e.g. TX's 30 Hz or RX's 16 kHz) stays on-screen.
    _displayMinFreq = _freqHz.front() / std::sqrt(2.0);
    _displayMaxFreq = _freqHz.back() * std::sqrt(2.0);
  }
  UpdateCurve();
}

void EqCurveWidget::SetGainRange(double minDb, double maxDb) {
  _minGain = minDb;
  _maxGain = maxDb;
  UpdateCurve();
  update();
}

void EqCurveWidget::SetPreampSpin(QDoubleSpinBox* preamp) {
  _preampSpin = preamp;
  if (preamp) {
    connect(preamp, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this]() { UpdateCurve(); update(); });
  }
}

void EqCurveWidget::SetGainSpins(const std::vector<QDoubleSpinBox*>& gains) {
  _gainSpins = gains;
  for (auto* spin : gains) {
    if (spin) {
      connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this]() { UpdateCurve(); update(); });
    }
  }
  // REAL BUG FIXED 2026-09-01: this used to only wire up FUTURE value
  // changes - UpdateCurve() was last called by SetFrequencies() (the
  // constructor call site always calls that first), before _gainSpins was
  // populated, so every band read as 0 and the drawn line sat flat at
  // preamp-only until the user nudged some slider. The band-point DOTS
  // never had this problem (paintEvent reads _gainSpins live), so on a
  // fresh settings load the dots showed the real saved gains while the
  // curve connecting them was simply wrong - exactly the kind of thing
  // that reads as "not pleasurable to look at" regardless of any styling.
  UpdateCurve();
  update();
}

void EqCurveWidget::SetShowAppliedResponse(bool applied) {
  _applied = applied;
  UpdateCurve();
  update();
}

void EqCurveWidget::UpdateCurve() {
  _curvePoints.clear();

  if (_freqHz.empty()) return;

  const size_t n = _freqHz.size();
  const double preamp = _preampSpin ? _preampSpin->value() : 0.0;

  // Real band control points in (log-frequency, gain) space - the values
  // the Catmull-Rom spline below actually passes through exactly.
  std::vector<double> logF(n);
  std::vector<double> gainAt(n);
  for (size_t i = 0; i < n; i++) {
    logF[i] = std::log10(_freqHz[i]);
    gainAt[i] = preamp + ((i < _gainSpins.size() && _gainSpins[i]) ? _gainSpins[i]->value() : 0.0);
  }

  const double minFreq = _displayMinFreq;
  const double maxFreq = _displayMaxFreq;
  if (_applied) {
    std::vector<double> levels(n, 0.0);
    for (size_t i = 0; i < n; i++) levels[i] = (i < _gainSpins.size() && _gainSpins[i]) ? _gainSpins[i]->value() : 0.0;
    constexpr int appliedPoints = 400;
    for (int i = 0; i <= appliedPoints; i++) {
      // The band frequencies themselves are put in too, so the line has its corners exactly on the band points.
      const double freq = minFreq * std::pow(maxFreq / minFreq, static_cast<double>(i) / appliedPoints);
      _curvePoints.push_back({freq, WdspEqResponseDb(_freqHz, levels, preamp, freq)});
    }
    for (const double band : _freqHz) _curvePoints.push_back({band, WdspEqResponseDb(_freqHz, levels, preamp, band)});
    std::sort(_curvePoints.begin(), _curvePoints.end());
    return;
  }
  const int pointCount = 200; // denser than the old 100 - the curve is smooth now, needs more samples to render that smoothness cleanly

  for (int i = 0; i <= pointCount; i++) {
    double t = static_cast<double>(i) / pointCount;
    double freq = minFreq * std::pow(maxFreq / minFreq, t);
    double lf = std::log10(freq);

    double gain;
    if (n == 1) {
      gain = gainAt[0];
    } else if (lf <= logF.front()) {
      gain = gainAt.front(); // flat extend below the first band, same as the old behavior
    } else if (lf >= logF.back()) {
      gain = gainAt.back(); // flat extend above the last band
    } else {
      // Find the band segment lf falls in, then evaluate the spline with
      // clamped phantom neighbors at either end of the whole band list
      // (duplicating the endpoint as its own neighbor) so the first/last
      // segments don't overshoot for lack of a real tangent-shaping point.
      size_t j = 0;
      for (; j + 1 < n; j++) {
        if (lf >= logF[j] && lf <= logF[j + 1]) break;
      }
      double p0 = (j == 0) ? gainAt[0] : gainAt[j - 1];
      double p1 = gainAt[j];
      double p2 = gainAt[j + 1];
      double p3 = (j + 2 < n) ? gainAt[j + 2] : gainAt[n - 1];
      double u = (lf - logF[j]) / (logF[j + 1] - logF[j]);
      gain = CatmullRom(p0, p1, p2, p3, u);
    }

    _curvePoints.push_back({freq, gain});
  }
}

void EqCurveWidget::paintEvent(QPaintEvent* /*event*/) {
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing);

  const int w = width();
  const int h = height();
  const int margin = kMargin;
  const double radius = 10.0;

  // Rounded card background, vertical gradient - same radius convention as
  // this app's QGroupBox/QTabWidget::pane cards (theme.hpp).
  QPainterPath cardPath;
  cardPath.addRoundedRect(QRectF(0.5, 0.5, w - 1.0, h - 1.0), radius, radius);
  QLinearGradient bgGradient(0, 0, 0, h);
  bgGradient.setColorAt(0.0, QColor("#1c1e23"));
  bgGradient.setColorAt(1.0, QColor("#101114"));
  painter.fillPath(cardPath, bgGradient);
  painter.setPen(QPen(QColor("#26282d"), 1));
  painter.drawPath(cardPath);
  painter.setClipPath(cardPath); // keep the grid/curve/labels from poking past the rounded corners

  const double minFreq = _displayMinFreq;
  const double maxFreq = _displayMaxFreq;
  const double minGain = _minGain;
  const double maxGain = _maxGain;

  auto xForFreq = [&](double freq) {
    return margin + (std::log10(freq) - std::log10(minFreq)) / (std::log10(maxFreq) - std::log10(minFreq)) * (w - 2 * margin);
  };
  auto yForGain = [&](double gain) { return h - margin - (gain - minGain) / (maxGain - minGain) * (h - 2 * margin); };

  // Vertical grid lines at each decade covering the display range.
  const double startDecade = std::pow(10.0, std::floor(std::log10(minFreq)));
  painter.setPen(QPen(QColor("#212328"), 1));
  for (double freq = startDecade; freq <= maxFreq; freq *= 10) {
    if (freq < minFreq) continue;
    int x = static_cast<int>(xForFreq(freq));
    painter.drawLine(x, margin, x, h - margin);
  }

  // Horizontal grid lines (gain) - 0dB emphasized as a real baseline, the
  // rest kept quiet so they read as a grid, not competing lines.
  for (double gain = _minGain; gain <= _maxGain + 0.01; gain += _maxGain - _minGain > 30.0 ? 10.0 : 5.0) {
    int y = static_cast<int>(yForGain(gain));
    if (std::fabs(gain) < 0.1) {
      painter.setPen(QPen(QColor("#3a3d44"), 1.5));
    } else {
      painter.setPen(QPen(QColor("#1c1e22"), 1));
    }
    painter.drawLine(margin, y, w - margin, y);
  }

  if (_curvePoints.size() > 1) {
    QPainterPath linePath;
    for (size_t i = 0; i < _curvePoints.size(); i++) {
      double x = xForFreq(_curvePoints[i].first);
      double y = yForGain(_curvePoints[i].second);
      if (i == 0) {
        linePath.moveTo(x, y);
      } else {
        linePath.lineTo(x, y);
      }
    }

    // Area fill under the curve down to the chart floor - same "area chart"
    // technique this app's own spectrum trace already uses
    // (spectrum_widget.cpp's own fillPath+QLinearGradient), reused here for
    // a consistent look rather than a plain bare line.
    QPainterPath fillPath = linePath;
    fillPath.lineTo(xForFreq(_curvePoints.back().first), h - margin);
    fillPath.lineTo(xForFreq(_curvePoints.front().first), h - margin);
    fillPath.closeSubpath();
    // Theme-aware, 2026-09-13 - these were hardcoded RGB decompositions of
    // the original Orange preset (#db6833 = 219,104,51, #f0915c =
    // 240,145,92); now derived from the live accent preset instead.
    QColor accent = AccentColorFor(this);
    QColor accentLight = AccentLightColorFor(this);
    QColor fillTop = accent; fillTop.setAlpha(90);
    QColor fillBottom = accent; fillBottom.setAlpha(0);
    QLinearGradient fillGradient(0, margin, 0, h - margin);
    fillGradient.setColorAt(0.0, fillTop);
    fillGradient.setColorAt(1.0, fillBottom);
    painter.fillPath(fillPath, fillGradient);

    // Soft glow behind the curve (a couple of wide, faint strokes under the
    // crisp top stroke) - cheap alternative to a real blur/graphics effect,
    // cost is negligible since this only repaints on a spin value change.
    QColor glowWide = accentLight; glowWide.setAlpha(60);
    painter.setPen(QPen(glowWide, 6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPath(linePath);
    QColor glowNarrow = accentLight; glowNarrow.setAlpha(110);
    painter.setPen(QPen(glowNarrow, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPath(linePath);
    painter.setPen(QPen(accentLight, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPath(linePath);
  }

  // Band points - a soft halo behind a solid center dot, sized to actually
  // read as "the real control points" against the now-smooth curve.
  // Per-band color + numeral, 2026-09-18 (user: "look at the equalisers in
  // that other project... i want something similar... i want our own design and
  // code") - see EqBandColor's own header remarks (theme.hpp) for why
  // this reuses the app's existing accent-preset palette rather than a
  // new rainbow. The numeral sits just above each dot in its own band
  // color, no background chip - matches this widget's existing "quiet"
  // dot styling rather than that other project's own larger numbered-node badges; kept
  // small enough that ten in a row over a log-frequency axis (denser at
  // the low end) don't collide.
  QFont bandLabelFont = painter.font();
  bandLabelFont.setPointSize(8);
  bandLabelFont.setBold(true);
  painter.setFont(bandLabelFont);
  for (size_t i = 0; i < _freqHz.size() && i < _gainSpins.size(); i++) {
    if (!_gainSpins[i]) continue;
    const QPointF pos = BandPointPos(i);
    double x = pos.x();
    double y = pos.y();
    const int bandIndex = static_cast<int>(i);
    const QColor bandColor = EqBandColor(bandIndex);
    const QColor bandLight = EqBandLightColor(bandIndex);

    painter.setPen(Qt::NoPen);
    QColor haloColor = bandLight;
    haloColor.setAlpha(70);
    painter.setBrush(haloColor);
    painter.drawEllipse(QPointF(x, y), 7.0, 7.0);
    painter.setPen(QPen(bandColor, 1.5));
    painter.setBrush(bandLight);
    painter.drawEllipse(QPointF(x, y), 3.5, 3.5);

    painter.setPen(bandLight);
    painter.drawText(QRectF(x - 10.0, y - 22.0, 20.0, 14.0), Qt::AlignCenter, QString::number(bandIndex + 1));
  }

  // Axes.
  painter.setPen(QPen(QColor("#3a3d44"), 1));
  painter.drawLine(margin, h - margin, w - margin, h - margin);
  painter.drawLine(margin, margin, margin, h - margin);

  // Frequency labels (one per decade gridline).
  QFont labelFont = painter.font();
  labelFont.setPointSize(9);
  labelFont.setBold(true);
  painter.setFont(labelFont);
  painter.setPen(QColor("#9a9ca3"));
  for (double freq = startDecade; freq <= maxFreq; freq *= 10) {
    if (freq < minFreq) continue;
    int x = static_cast<int>(xForFreq(freq));
    QString label = freq >= 1000 ? QString("%1k").arg(freq / 1000.0) : QString::number(static_cast<int>(freq));
    painter.drawText(x - 20, h - margin + 6, 40, 18, Qt::AlignCenter, label);
  }

  // Gain labels - REAL BUG FIXED 2026-09-01: these used to be drawn at
  // x=-35, entirely outside the widget's own left edge (the axis label
  // reading "Gain (dB)" a bit further left made this easy to miss - the
  // actual per-line numbers along that axis were never visible at all).
  // Now drawn inside the left margin, right-aligned against the axis line.
  for (double gain = _minGain; gain <= _maxGain + 0.01; gain += _maxGain - _minGain > 30.0 ? 10.0 : 5.0) {
    int y = static_cast<int>(yForGain(gain));
    painter.drawText(2, y - 8, margin - 6, 16, Qt::AlignRight | Qt::AlignVCenter, QString::number(static_cast<int>(gain)));
  }

  // Axis labels.
  QFont axisFont = painter.font();
  axisFont.setPointSize(10);
  axisFont.setBold(true);
  painter.setFont(axisFont);
  painter.setPen(QColor("#c7c9d1"));
  painter.drawText(margin, h - 16, w - 2 * margin, 16, Qt::AlignCenter, "Frequency (Hz)");
  painter.save();
  painter.translate(14, margin + (h - 2 * margin) / 2);
  painter.rotate(-90);
  painter.drawText(-40, -10, 80, 20, Qt::AlignCenter, "Gain (dB)");
  painter.restore();
}

QPointF EqCurveWidget::BandPointPos(size_t index) const {
  if (index >= _freqHz.size() || index >= _gainSpins.size() || !_gainSpins[index]) return {};
  const int w = width();
  const int h = height();
  const double minFreq = _displayMinFreq;
  const double maxFreq = _displayMaxFreq;
  const double minGain = _minGain;
  const double maxGain = _maxGain;
  const double x = kMargin + (std::log10(_freqHz[index]) - std::log10(minFreq)) / (std::log10(maxFreq) - std::log10(minFreq)) * (w - 2 * kMargin);
  const double gain = _gainSpins[index]->value() + (_preampSpin ? _preampSpin->value() : 0.0);
  const double y = h - kMargin - (gain - minGain) / (maxGain - minGain) * (h - 2 * kMargin);
  return {x, y};
}

bool EqCurveWidget::event(QEvent* ev) {
  // Per-band hover tooltip, 2026-09-18 (user: "can you add a toll tips
  // feature to each band on the equalisers") - QEvent::ToolTip is Qt's own
  // hover-timer-driven event (the same mechanism setToolTip() uses
  // internally), so this fires exactly when a static tooltip would, just
  // with a chance to pick WHICH band based on cursor position first.
  if (ev->type() == QEvent::ToolTip) {
    auto* helpEvent = static_cast<QHelpEvent*>(ev);
    // Same 3.5px dot radius paintEvent draws, plus slack so the tooltip
    // doesn't require pixel-perfect aim - the halo (7px) is the real
    // visible/hoverable target, not just the solid center.
    constexpr double kHitRadius = 9.0;
    int nearest = -1;
    double nearestDist = kHitRadius;
    for (size_t i = 0; i < _freqHz.size() && i < _gainSpins.size(); i++) {
      if (!_gainSpins[i]) continue;
      const QPointF pos = BandPointPos(i);
      const double dist = std::hypot(helpEvent->pos().x() - pos.x(), helpEvent->pos().y() - pos.y());
      if (dist <= nearestDist) { nearest = static_cast<int>(i); nearestDist = dist; }
    }
    if (nearest >= 0) {
      const double freq = _freqHz[nearest];
      const double gain = _gainSpins[nearest]->value() + (_preampSpin ? _preampSpin->value() : 0.0);
      const QString freqText = freq >= 1000 ? QString("%1 kHz").arg(freq / 1000.0, 0, 'f', freq < 10000 ? 2 : 1) : QString("%1 Hz").arg(static_cast<int>(freq));
      QToolTip::showText(helpEvent->globalPos(),
                          QString("Band %1 \xe2\x80\x94 %2\n%3%4 dB")
                              .arg(nearest + 1)
                              .arg(freqText)
                              .arg(gain >= 0 ? "+" : "")
                              .arg(gain, 0, 'f', 1),
                          this);
    } else if (!toolTip().isEmpty()) {
      QToolTip::showText(helpEvent->globalPos(), toolTip(), this);   // away from the points: what the graph is
    } else {
      QToolTip::hideText();
      ev->ignore();
    }
    return true;
  }
  return QWidget::event(ev);
}

int EqCurveWidget::BandAt(const QPointF& pos) const {
  constexpr double kHitRadius = 12.0;
  int nearest = -1;
  double nearestDist = kHitRadius;
  for (size_t i = 0; i < _freqHz.size() && i < _gainSpins.size(); i++) {
    if (!_gainSpins[i]) continue;
    const QPointF p = BandPointPos(i);
    const double dist = std::hypot(pos.x() - p.x(), pos.y() - p.y());
    if (dist <= nearestDist) { nearest = static_cast<int>(i); nearestDist = dist; }
  }
  return nearest;
}

void EqCurveWidget::mousePressEvent(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton) return;
  const int band = BandAt(event->position());
  if (band >= 0 && _gainSpins[band]->isEnabled()) {
    _dragBand = band;
    setCursor(Qt::SizeVerCursor);
  }
}

void EqCurveWidget::mouseMoveEvent(QMouseEvent* event) {
  if (_dragBand >= 0 && (event->buttons() & Qt::LeftButton)) {
    const double minGain = _minGain;
    const double maxGain = _maxGain;
    const double plotH = height() - 2.0 * kMargin;
    if (plotH <= 0.0) return;
    // Inverse of BandPointPos's y mapping; the drawn gain includes the preamp, the spin box does not.
    const double shown = minGain + (height() - kMargin - event->position().y()) / plotH * (maxGain - minGain);
    QDoubleSpinBox* spin = _gainSpins[static_cast<size_t>(_dragBand)];
    spin->setValue(std::clamp(shown - (_preampSpin ? _preampSpin->value() : 0.0), spin->minimum(), spin->maximum()));
    return;
  }
  const int band = BandAt(event->position());
  if (band >= 0 && _gainSpins[band]->isEnabled()) setCursor(Qt::SizeVerCursor);
  else unsetCursor();
}

void EqCurveWidget::mouseReleaseEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) _dragBand = -1;
}

} // namespace hl2::gui
