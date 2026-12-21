#pragma once

#include <QWidget>
#include <utility>
#include <vector>

namespace hl2::gui {

// Smith chart for the Antenna Analyzer sweep (2026-09-01, user: "have a
// look at the smith charting"). Deliberately does NOT plot real impedance
// points - this app only measures SWR magnitude (two simple diode-detector
// ADC channels, AIN1/AIN2 - see Hl2NativeSwrCalculator's own remarks),
// never phase, so there is no way to know WHERE on a given |Gamma| circle
// the true impedance actually sits. What this draws instead, honestly:
// the standard Smith chart resistance/reactance grid as background
// context, plus one constant-SWR circle per swept frequency (radius =
// |Gamma| = (SWR-1)/(SWR+1), centered at the chart's own origin - every
// point on that circle is an equally-valid candidate impedance for that
// measured SWR). Color-graded from the sweep's start frequency to its
// stop frequency so the eye can still track "did the match get better or
// worse toward one end" even without seeing individual points move.
class SmithChartWidget : public QWidget {
    Q_OBJECT

public:
    explicit SmithChartWidget(QWidget* parent = nullptr);

    void SetFrequencyRangeMhz(double startMhz, double stopMhz);
    void ClearPoints();
    void AddPoint(double freqMhz, double swr);

    QSize minimumSizeHint() const override { return {320, 320}; }
    QSize sizeHint() const override { return {480, 480}; }

private:
    void paintEvent(QPaintEvent* event) override;

    double _startMhz = 0.0;
    double _stopMhz = 1.0;
    std::vector<std::pair<double, double>> _points; // (freqMhz, swr), in sweep order
};

} // namespace hl2::gui
