#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>
#include <vector>

class QSplitter;

namespace hl2::gui {

class SpectrumWidget;
class WaterfallWidget;

// The spectrum and waterfall of a network receiver, drawn as RX1's are: click to tune, wheel to step, Ctrl+wheel to zoom.
class KiwiSpectrumView : public QWidget {
    Q_OBJECT

public:
    explicit KiwiSpectrumView(QWidget* parent = nullptr);

    // What the next lines cover. A change clears the picture unless `keepPicture` (a local receiver retuning, as RX1 does).
    void SetSpan(double lowKhz, double highKhz, bool keepPicture = false);
    void SetPeakHold(bool on);
    void SetNoiseFloorShown(bool on);
    void SetWaterfallAgc(bool on);   // off holds the colour levels where they are
    void SetLowerView(QWidget* view);   // shown in place of the waterfall; null brings the waterfall back
    void SetTuned(double khz, int lowHz, int highHz);
    void AddLine(const std::vector<float>& dbm);
    void Clear();
    void SetReadout(QWidget* readout);   // sits over the top of the spectrum, as RX1's frequency does

signals:
    void TuneRequested(double khz);
    void StepRequested(int steps);
    void ZoomRequested(int steps);
    void RowDrawn(const std::vector<float>& row, double floorDb);

protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void PlaceReadout();
    void PushRow(const std::vector<float>& dbm);
    void Glide();
    void ShowTuned();

    double _low = 0.0, _high = 30000.0, _tuned = 14074.0;
    int _passLow = 300, _passHigh = 2700;
    SpectrumWidget* _spectrum = nullptr;
    WaterfallWidget* _waterfall = nullptr;
    QWidget* _readout = nullptr;
    QSplitter* _split = nullptr;
    QWidget* _lower = nullptr;
    int _pressX = -1, _pressY = -1;
    std::vector<float> _trace;
    std::vector<float> _drawn;   // the trace as drawn: eased over time, so that it does not jitter
    // Receivers may send only a few lines a second: rows in between are blended, so the picture moves steadily.
    std::vector<float> _from, _to;
    QTimer _glide;
    QElapsedTimer _sinceLine;
    double _lineMs = 0.0;        // the usual time between lines, as measured
    double _floor = -110.0;      // follows the band noise, so the levels suit every receiver
};

// A signal meter marked in S points, with a peak that falls back slowly.
class KiwiSignalMeter : public QWidget {
    Q_OBJECT

public:
    explicit KiwiSignalMeter(QWidget* parent = nullptr);

    void SetDbm(double dbm);
    void Clear();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    double _dbm = -127.0;
    double _peak = -127.0;
    bool _live = false;
};

} // namespace hl2::gui
