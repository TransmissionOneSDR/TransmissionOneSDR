#pragma once

#include <QMainWindow>
#include <QPointF>
#include <QString>
#include <vector>
#include <QStringList>

#include "hl2/antenna/wire_antenna.hpp"

class QCloseEvent;
class QHideEvent;
class QShowEvent;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QPushButton;
class QLabel;

namespace hl2::gui {

class MainWindow;
class SwrSweepChartWidget;
class SmithChartWidget;

// AntennaAnalyzerWindow (2026-09-01, user: "continue with the antenna
// analyzer") - a real SWR-vs-frequency sweep, built on top of two same-day
// findings that made it possible: the HL2 DOES have its own onboard
// reflected-power sensor after all (Hl2NativeSwrCalculator, see
// hl2_native_swr.hpp's own remarks - the ORIGINAL 2026-08-31 research
// concluding "not buildable" was wrong, see
// a project note in
// memory for the full corrected trail), and RX1/RX2's frequency+meters are
// now readable from anywhere via MainWindow's own existing members.
//
// Deliberately owns NO TX-keying logic of its own - every actual key-up
// during a sweep runs through MainWindow's real, already-approved TUNE
// code path (_tuneButton->setChecked(true/false), see
// MainWindow::AntennaSweepKeyAndMeasure's own remarks) at whatever Tune
// Power is already configured on the bottom transport bar - this sweep is
// "click TUNE repeatedly at stepped frequencies," not a new independent TX
// mechanism, matching the project's standing rule.
// This window is pure UI (spin boxes + chart + Start/Stop) - the actual
// step/measure state machine lives in MainWindow (friend access), same
// "MainWindow alone owns the wiring" discipline as every other TX-adjacent
// window in this app.
//
// Same hide-not-destroy/persisted-geometry/"shown"-in-MainWindow::
// closeEvent pattern as every other floating window here (see
// CfcConfigWindow's own header remarks for the fullest write-up).
class AntennaAnalyzerWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit AntennaAnalyzerWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    AntennaAnalyzerWindow(const AntennaAnalyzerWindow&) = delete;
    AntennaAnalyzerWindow& operator=(const AntennaAnalyzerWindow&) = delete;

    // Driven by MainWindow's own sweep engine (main_window.cpp) as a sweep
    // progresses - this class never touches the radio/session itself.
    void SetSweepRunning(bool running);
    void SetStatusText(const QString& text);
    /// Target forward power for a constant-power sweep, in watts; 0 when the option is off.
    [[nodiscard]] double ConstantPowerTargetWatts() const;
    void AddSweepPoint(double freqMhz, double swr);
    /// The sweep so far, as (frequency in MHz, SWR) points: the Antenna Designer lays it over its predicted curve.
    [[nodiscard]] const std::vector<QPointF>& SweepPoints() const { return _sweepPoints; }
    void SweepFinished(const QString& summaryText);

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void BuildUi();
    void OnStartClicked();
    void OnStopClicked();
    void OnSaveCsvClicked();
    // 2026-10-27 additions: band presets, multi-band runs, stored sweeps to compare against, the Designer's prediction on the chart,
    // and an optional stop when the SWR passes a limit.
    void BeginSweep();
    void StartNextBand();
    void OnMultiBandClicked();
    void OnBandPicked(int index);
    void OnStoreClicked();
    void OnLoadCsvClicked();
    void OnDeleteStoredClicked();
    void UpdateComparison();
    void RefreshPrediction();
    void LoadStored();
    void SaveStored() const;
    void FinishMultiRun(const QString& why);
    [[nodiscard]] std::vector<hl2::antenna::SwrPoint> CurrentSweep() const;
    void UpdateEstimateLabel();
    void UpdateMarker();
    void UpdateTrimAdvice();
    void StoreSweep(const QString& name);
    [[nodiscard]] QString SweepName() const;   // antenna (if named), date and time
    // Bandwidth/resonance report, 2026-09-05 (user: "a full-blown antenna
    // analysis suite would be nice to have") - scans _sweepPoints (this
    // window's own copy, kept purely for this and CSV export - MainWindow's
    // own sweep engine only tracks the single best point, never a full
    // list) for the min/max frequency staying at or under a standard 2:1
    // SWR threshold. Deliberately NOT user-configurable - 2:1 is the
    // conventional "usable" ham-radio threshold everywhere else in this
    // app's own documentation/UI already assumes, and a fixed threshold
    // keeps this from becoming its own settings surface for a one-line
    // report.
    [[nodiscard]] QString ComputeBandwidthReport() const;

    MainWindow* _mainWindow; // not owned

    QDoubleSpinBox* _startMhzSpin = nullptr;
    QDoubleSpinBox* _stopMhzSpin = nullptr;
    QSpinBox* _stepKhzSpin = nullptr;
    QSpinBox* _dwellMsSpin = nullptr;
    QCheckBox* _constantPowerCheck = nullptr;
    QDoubleSpinBox* _targetWattsSpin = nullptr;
    QPushButton* _startButton = nullptr;
    QPushButton* _stopButton = nullptr;
    QPushButton* _saveCsvButton = nullptr;
    QLabel* _estimateLabel = nullptr;
    QLabel* _statusLabel = nullptr;
    QLabel* _bestMatchLabel = nullptr;
    QLabel* _bandwidthLabel = nullptr;
    // Full sweep point list, 2026-09-05 - see ComputeBandwidthReport's own
    // remarks for why this window keeps its own copy rather than asking
    // MainWindow for one (MainWindow's sweep engine never needed a full
    // list before now, only the running best point for live safety
    // display - adding one there just for this UI-side feature would be
    // more invasive than this window remembering what it's already been
    // handed via AddSweepPoint).
    std::vector<QPointF> _sweepPoints;
    struct StoredSweep {
        QString name;
        std::vector<QPointF> points;
    };
    std::vector<StoredSweep> _stored;
    QComboBox* _bandCombo = nullptr;
    QComboBox* _compareCombo = nullptr;
    QCheckBox* _predictionCheck = nullptr;
    QCheckBox* _limitCheck = nullptr;
    QDoubleSpinBox* _limitSpin = nullptr;
    QPushButton* _multiBandButton = nullptr;
    QCheckBox* _quickCheck = nullptr;
    QPushButton* _bestButton = nullptr;
    QComboBox* _antennaCombo = nullptr;
    QLabel* _trimLabel = nullptr;
    class QTimer* _markerTimer = nullptr;
    double _operatingMhz = 0.0;   // RX1 as it was when the sweep started
    QPushButton* _storeButton = nullptr;
    QPushButton* _deleteStoredButton = nullptr;
    QLabel* _compareLabel = nullptr;
    QLabel* _multiBandLabel = nullptr;
    bool _running = false;
    bool _finishedNormally = false;
    bool _multiRunActive = false;
    bool _limitTripped = false;
    std::vector<hl2::antenna::BandRange> _bandQueue;   // bands still to sweep in a multi-band run
    QString _currentBandName;
    QStringList _multiResults;
    SwrSweepChartWidget* _chart = nullptr;
    // Smith chart, 2026-09-01 (user: "have a look at the smith charting") -
    // see SmithChartWidget's own header remarks for why this draws
    // constant-SWR rings rather than plotted impedance points (this app
    // only ever measures SWR magnitude, never phase). A second tab
    // alongside the linear chart, not a replacement - both get every
    // point via the same AddSweepPoint/ClearPoints/SetFrequencyRangeMhz
    // calls, right alongside _chart's own.
    SmithChartWidget* _smithChart = nullptr;
};

} // namespace hl2::gui
