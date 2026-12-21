#pragma once

#include <QElapsedTimer>
#include <QWidget>

#include <vector>

#include "spectrum_insight.hpp"

namespace hl2::gui {

/// Spectrum Insight overlay (2026-10-17): a see-through layer over whichever spectrum renderer (QPainter/OpenGL/QRhi) is
/// current, like NotchOverlay. One optional extra, switched in Settings > Display (qApp properties, shared by RX1
/// and RX2): labelled markers on the strongest peaks. Mouse-transparent, so click-to-tune and the
/// wheel keep reaching the spectrum. MainWindow feeds it each new spectrum frame.
class SpectrumInsightOverlay : public QWidget {
public:
    explicit SpectrumInsightOverlay(QWidget* stack);

    /// A new spectrum frame (per-column dB, the dB range the renderer uses, and the visible frequency range in Hz,
    /// 0/0 when unknown). Does nothing, and hides the overlay, when every extra is switched off.
    void Feed(const std::vector<float>& dbValues, float minDb, float maxDb, double minHz, double maxHz);

    /// RX2's overlay does not differ in behaviour; kept so the accent follows the right receiver.
    void SetIsRx2(bool rx2) { _isRx2 = rx2; }

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void Relayout();
    /// The y span (widget pixels) the trace's dB range maps onto: below the ruler strip on the QPainter renderer, the whole
    /// height on the GPU renderers (they draw the trace across the full widget).
    void TraceSpan(int& top, int& height) const;

    QWidget* _stack;
    bool _isRx2 = false;
    std::vector<float> _db;
    float _minDb = -140.0f;
    float _maxDb = -20.0f;
    double _minHz = 0.0;
    double _maxHz = 0.0;
    bool _markers = false;
    int _markerCount = 4;
    InsightPeakHold _peakHold;
    std::vector<InsightPeak> _markerPeaks; // the markers to draw, after peak hold
    QElapsedTimer _clock;
    bool _clockStarted = false;
};

} // namespace hl2::gui
