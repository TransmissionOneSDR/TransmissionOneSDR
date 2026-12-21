#pragma once

#include <QWidget>

class QDoubleSpinBox;

namespace hl2::gui {

// Small vertical bar showing one EQ band's current gain, purely decorative -
// 2026-09-01, user: "is there a better looking equaliser table" (after the
// EqCurveWidget graph redesign, about the plain row of frequency-label +
// disabled-until-connected spinbox columns below it). Sits above the real
// QDoubleSpinBox in each band column (settings_window.cpp's own
// BuildTxProcessingTab/BuildRxEqTab) - that spinbox stays the actual editable
// control (enabled once connected, same as every other setting in this
// app) and the only thing persisted/read elsewhere; this widget just
// mirrors its value visually, same "hidden data model, separate display"
// split RX EQ's own int-to-double conversion already uses for EqCurveWidget
// (see BuildRxEqTab's own gainDouble remarks).
class EqBandMeter : public QWidget {
  Q_OBJECT

 public:
  explicit EqBandMeter(QWidget* parent = nullptr);

  // Spin box to mirror - fixed -20..20 dB range, matching every EQ band
  // spinbox in this app. Repaints on every value change.
  void SetSpin(QDoubleSpinBox* spin);

  // Vertical range in dB (default -20..+20); the CFC compression strips use 0..40.
  void SetGainRange(double minDb, double maxDb) { _minGain = minDb; _maxGain = maxDb; update(); }

  // Which band (0-based) this meter belongs to, 2026-09-18 - selects its
  // dot/track color from theme.hpp's own EqBandColor/EqBandLightColor, so
  // this meter and its matching dot on EqCurveWidget share one color,
  // same "trace a band across the whole EQ at a glance" idea as
  // EqCurveWidget's own band-index remarks. Unset (-1) keeps the single
  // app accent color this widget always used before, so nothing looks
  // different until a caller actually opts in. Also feeds the tooltip
  // (see SetFrequencyHz's own remarks) - "Band N" needs the 1-based index.
  void SetBandIndex(int index) { _bandIndex = index; UpdateTooltip(); update(); }

  // This band's real center frequency (Hz), 2026-09-18 (user: "can you add
  // a toll tips feature to each band on the equalisers") - this widget
  // itself never needed to know its own frequency before now (paintEvent
  // only ever reads the mirrored gain), so callers must set it explicitly;
  // used only to build the hover tooltip text ("Band N - freq - gain dB"),
  // same info EqCurveWidget's own per-dot tooltip shows for its matching
  // point on the curve. A single static setToolTip() call is enough here
  // (unlike EqCurveWidget, this widget only ever represents ONE band).
  void SetFrequencyHz(double freqHz) { _freqHz = freqHz; UpdateTooltip(); }

  QSize minimumSizeHint() const override { return {28, 64}; }
  QSize sizeHint() const override { return {32, 72}; }

 private:
  void paintEvent(QPaintEvent* event) override;
  // Drag (2026-10-08, user: the equalisers needed a click on the up/down arrows to move - wanted drag): pressing or dragging up/down on
  // the strip sets the mirrored spin box to the gain under the cursor, so the strip itself works as a fader. Ignored while the spin box
  // is disabled (not connected yet), like the spin box itself.
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void SetGainFromY(double y);
  void UpdateTooltip();

  QDoubleSpinBox* _spin = nullptr;
  int _bandIndex = -1;
  double _freqHz = 0.0;
  double _minGain = -20.0;
  double _maxGain = 20.0;
};

} // namespace hl2::gui
