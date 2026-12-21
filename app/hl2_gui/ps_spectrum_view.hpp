#pragma once

#include <QElapsedTimer>
#include <QWidget>
#include <functional>
#include <vector>

#include "hl2/wdsp/ps_spectrum.hpp"

class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTimer;

namespace hl2::gui {

/// Live spectrum of the PureSignal feedback receiver (the coupler copy of what the radio really transmits), with a held reference trace and the
/// two-tone intermodulation read-out, so the effect of the correction can be seen and compared. Levels are dB below the strongest peak.
class PsSpectrumView : public QWidget {
    Q_OBJECT
public:
    explicit PsSpectrumView(QWidget* parent = nullptr);

    void SetSource(hl2::wdsp::PsSpectrum* source) { _source = source; }
    /// True while PureSignal is on: the view refreshes; otherwise it shows a hint and stops.
    void SetActive(bool active);
    /// The pause-correction button follows what the main window actually did.
    void SetCorrectionPaused(bool paused);
    /// Tells the view whether PureSignal currently applies a learned correction (used by the one-click comparison to know when the relearn is done).
    void SetCorrectionAppliedProbe(std::function<bool()> probe) { _appliedProbe = std::move(probe); }

    /// True when the held trace can fairly be set against the live one: held with the correction off, and of the same two tones.
    [[nodiscard]] bool Comparable() const;

signals:
    void correctionPauseRequested(bool paused);
    /// The tone figures after each refresh, hold or clear.
    void reportsChanged(const hl2::wdsp::ToneReport& now, const hl2::wdsp::ToneReport& held, bool comparable);

private:
    class Plot;
    void Refresh();
    void HoldCurrent();
    void ClearHold();
    void UpdateReadout();
    void StartCompare();
    void CompareTick();
    void EndCompare(const QString& note);

    hl2::wdsp::PsSpectrum* _source = nullptr;
    Plot* _plot = nullptr;
    QLabel* _title = nullptr;
    bool _heldUncorrected = false;   // the correction was not applied when the held trace was taken
    QLabel* _readout = nullptr;
    QComboBox* _span = nullptr;
    QComboBox* _range = nullptr;
    QSpinBox* _averages = nullptr;
    QPushButton* _hold = nullptr;
    QPushButton* _clearHold = nullptr;
    QPushButton* _pause = nullptr;
    QPushButton* _compare = nullptr;
    QTimer* _compareTimer = nullptr;
    enum class CompareStep { Idle, Uncorrected, Relearning } _compareStep = CompareStep::Idle;
    QElapsedTimer _compareClock;
    QString _compareNote;
    std::function<bool()> _appliedProbe;
    QTimer* _timer = nullptr;
    bool _active = false;
    std::vector<float> _current;
    std::vector<float> _held;
    hl2::wdsp::ToneReport _currentReport;
    hl2::wdsp::ToneReport _heldReport;
    double _binHz = 1.0;
};

} // namespace hl2::gui
