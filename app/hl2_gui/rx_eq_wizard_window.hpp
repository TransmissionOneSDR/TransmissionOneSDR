#pragma once

#include <QMainWindow>
#include <vector>

class QCloseEvent;
class QLabel;
class QPushButton;
class QProgressBar;
class QCheckBox;
class QDoubleSpinBox;

namespace hl2::gui {

class MainWindow;
class EqCurveWidget;
class ScrollFit;

// RX EQ Wizard (2026-09-27, user: modeled on home-cinema AV receiver "room
// correction" wizards - Audyssey/YPAO/Dirac Live - "my home cinema
// receiver setup... with a microphone connected and it analysis it") -
// see hl2/audio/rx_eq_analysis.hpp's own top remarks for the full design
// and how this differs from the TX Mic Wizard (corrects what the operator
// HEARS, via headphones/speakers/room, not the radio's own audio).
//
// Owns NO playback/capture/sequencing logic itself - MainWindow owns the
// real WASAPI player+capture pair this calibration opens (temporary,
// closed again when the wizard finishes or is closed mid-run - see
// MainWindow::StartRxEqCalibration's own remarks) and calls back into
// this window with progress/results, same "MainWindow alone owns the
// wiring" discipline as TxMicWizardWindow and every other TX-adjacent
// window in this app. Unlike every TX-adjacent window, this one has
// nothing to do with the radio or PTT at all - it can run whether or not
// a radio is even connected.
class RxEqWizardWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit RxEqWizardWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    RxEqWizardWindow(const RxEqWizardWindow&) = delete;
    RxEqWizardWindow& operator=(const RxEqWizardWindow&) = delete;

    // Driven by MainWindow as a calibration run progresses/completes.
    void OnCalibrationStarted();
    // bandIndex/bandCount: 1-based for display ("Testing band 3 of 10").
    void OnBandStarted(int bandIndex, int bandCount, double frequencyHz);
    void OnCalibrationFinished(const std::vector<double>& suggestedGainsDb, const std::vector<double>& currentGainsDb);
    // The calibration's own WasapiPlayer/WasapiCapture failed to open at
    // all (e.g. no audio devices available) - distinct from a normal
    // finish so this window never mistakes "nothing measured" for a real
    // result.
    void OnCalibrationFailed(const QString& reason);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();
    void OnResetClicked();
    QPushButton* _resetButton = nullptr;
    ScrollFit* _scrollFit = nullptr;   // scrolls the content and keeps the window height fitted to it
    void OnStartClicked();
    void OnApplyClicked();

    MainWindow* _mainWindow; // not owned

    QLabel* _introLabel = nullptr;
    QPushButton* _startButton = nullptr;
    QProgressBar* _bandProgress = nullptr;
    QLabel* _statusLabel = nullptr;

    QWidget* _resultsGroup = nullptr; // hidden until a result exists
    EqCurveWidget* _eqPreviewCurve = nullptr;
    std::vector<QDoubleSpinBox*> _eqPreviewSpins; // hidden, hold SUGGESTED values only - feed _eqPreviewCurve via the same real widget the actual RX Graphic EQ tab uses
    QDoubleSpinBox* _eqPreviewPreampSpin = nullptr; // hidden, always 0 - this wizard doesn't suggest a preamp change, only per-band shape (same choice as the TX EQ wizard)
    QCheckBox* _applyEqCheck = nullptr;

    QPushButton* _applyButton = nullptr;
    QPushButton* _closeButton = nullptr;
    QLabel* _applyStatusLabel = nullptr;

    std::vector<double> _lastSuggestedGainsDb;
    bool _hasResult = false;
};

} // namespace hl2::gui
