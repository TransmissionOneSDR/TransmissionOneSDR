#pragma once

#include <QString>
#include <QWidget>
#include <vector>

class QContextMenuEvent;
class QPainter;

namespace hl2::gui {

// SWR-vs-frequency chart for the Antenna Analyzer sweep (2026-09-01) - same
// custom-QPainter-widget approach as EqCurveWidget (eq_curve_widget.hpp),
// just a linear MHz axis instead of a log-Hz one (a sweep range is narrow,
// a handful of MHz at most, so log spacing would waste most of the width).
// Points are appended live as MainWindow's own sweep engine measures each
// step (AddPoint), not computed from spin values like EqCurveWidget's own
// curve - this widget owns no sweep logic itself, purely a renderer.
class SwrSweepChartWidget : public QWidget {
    Q_OBJECT

public:
    explicit SwrSweepChartWidget(QWidget* parent = nullptr);

    // Sets the x-axis bounds before a sweep starts - call once per sweep,
    // before the first AddPoint.
    void SetFrequencyRangeMhz(double startMhz, double stopMhz);
    void ClearPoints();
    void AddPoint(double freqMhz, double swr);

    [[nodiscard]] const std::vector<std::pair<double, double>>& Points() const { return _points; }

    // 2026-10-27: a stored sweep drawn behind the live one for before/after comparison (empty clears it), and the Antenna Designer's
    // predicted curve as a dashed line. Hovering shows the frequency and SWR under the mouse; a click pins that reading.
    void SetReferenceCurve(std::vector<std::pair<double, double>> points, const QString& label);
    void SetPredictionCurve(std::vector<std::pair<double, double>> points);
    /// The frequency RX1 is on, drawn as an upright marker on the classic graph (0 = none).
    void SetMarkerMhz(double mhz);

    /// 0 classic line graph, 1 colour strip, 2 bars (swr_looks.hpp). The classic graph keeps hover and pinned readings.
    void SetLook(int look);
    [[nodiscard]] int Look() const { return _look; }
    /// The band plan (CW, data, SSB, FM) and the FT8, FT4 and WSPR frequencies drawn in a strip under the graph; one choice for every chart (right-click menu).
    [[nodiscard]] static bool BandStripOn();
    static void SetBandStripOn(bool on);
    void AddLookMenu(class QMenu& menu);

    QSize minimumSizeHint() const override { return {160, 150}; }   // narrow enough to fit any strip or HUD: the chart shrinks with its space, nothing scrolls sideways
    QSize sizeHint() const override { return {700, 320}; }

signals:
    /// A left click on the classic graph, at this frequency.
    void FrequencyClicked(double mhz);

private:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    [[nodiscard]] int StripHeight() const;
    void PaintStrip(QPainter& painter, int top, double left, double right) const;

    int _look = 0;
    bool _rightUnpinned = false;
    double _startMhz = 0.0;
    double _stopMhz = 1.0;
    std::vector<std::pair<double, double>> _points; // (freqMhz, swr), in sweep order
    std::vector<std::pair<double, double>> _reference;
    std::vector<std::pair<double, double>> _prediction;
    QString _referenceLabel;
    double _hoverMhz = -1.0;    // < 0 when the mouse is outside the plot
    double _pinnedMhz = -1.0;   // < 0 when nothing is pinned
    double _markerMhz = 0.0;
};

} // namespace hl2::gui
