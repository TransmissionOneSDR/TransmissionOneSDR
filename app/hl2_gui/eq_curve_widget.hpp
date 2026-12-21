#pragma once

#include <QWidget>
#include <array>
#include <vector>

class QDoubleSpinBox;

namespace hl2::gui {

// EQ curve visualization widget - displays frequency response curve based on spinbox values
class EqCurveWidget : public QWidget {
  Q_OBJECT

 public:
  explicit EqCurveWidget(QWidget* parent = nullptr);

  // Set the EQ band frequencies (Hz) - call once at construction
  void SetFrequencies(const std::vector<double>& freqHz);

  // Set spinbox pointers to monitor for value changes
  void SetPreampSpin(QDoubleSpinBox* preamp);
  // Vertical range in dB (default -20..+20). The CFC curve window uses 0..40 for its compression graph.
  void SetGainRange(double minDb, double maxDb);
  void SetGainSpins(const std::vector<QDoubleSpinBox*>& gains);
  /// Draws the line the way WDSP's equaliser really responds (eq_response.hpp) instead of a smooth line through the
  /// band points. For the graphs that drive WDSP's equaliser.
  void SetShowAppliedResponse(bool applied);
  /// The line as drawn: (Hz, dB) points, left to right.
  [[nodiscard]] const std::vector<std::pair<double, double>>& CurvePoints() const { return _curvePoints; }

  QSize minimumSizeHint() const override { return {400, 150}; }
  QSize sizeHint() const override { return {600, 200}; }

 private:
  void paintEvent(QPaintEvent* event) override;
  // Per-band hover tooltip, 2026-09-18 (user: "can you add a toll tips
  // feature to each band on the equalisers") - one widget draws all ten
  // dots, so this can't be a single static setToolTip() the way
  // EqBandMeter's own per-instance tooltip works; overriding event() to
  // handle QEvent::ToolTip (fired by Qt's own hover-timer, same mechanism
  // setToolTip() itself uses under the hood) and hit-testing the cursor
  // against each dot's real on-screen position is the standard Qt idiom
  // for a multi-target tooltip inside one custom-painted widget.
  bool event(QEvent* event) override;
  // Drag (2026-10-08, user: the equalisers needed a click on the up/down arrows to move - wanted drag): press on a band's dot and drag
  // up/down to set that band's spin box. Ignored while the spin box is disabled (not connected yet).
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  [[nodiscard]] int BandAt(const QPointF& pos) const;
  int _dragBand = -1;
  bool _applied = false;
  double _minGain = -20.0;
  double _maxGain = 20.0;
  void UpdateCurve();
  // Shared by paintEvent and the tooltip hit-test so the two can never
  // disagree about where a dot actually is - same xForFreq/yForGain math,
  // computed once per call rather than duplicated.
  [[nodiscard]] QPointF BandPointPos(size_t index) const;

  std::vector<double> _freqHz;
  QDoubleSpinBox* _preampSpin = nullptr;
  std::vector<QDoubleSpinBox*> _gainSpins;
  std::vector<std::pair<double, double>> _curvePoints; // freq (log Hz), gain (dB)
  double _displayMinFreq = 100.0;
  double _displayMaxFreq = 10000.0;
  // Shared with paintEvent's own axis math - see BandPointPos's own remarks
  // for why this needs to be one named constant, not a literal duplicated
  // in two places.
  static constexpr int kMargin = 40;
};

} // namespace hl2::gui
