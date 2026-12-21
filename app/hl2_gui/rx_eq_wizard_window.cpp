#include "rx_eq_wizard_window.hpp"
#include "window_options_menu.hpp"

#include <QCheckBox>
#include <QCloseEvent>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>
#include <QWidget>

#include "auto_height_window.hpp"
#include "eq_curve_widget.hpp"
#include "main_window.hpp"
#include "radio_constants.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {
QString FormatDb(double v) { return QString("%1 dB").arg(v, 0, 'f', 1); }
} // namespace

RxEqWizardWindow::RxEqWizardWindow(MainWindow* mainWindow, QWidget* parent) : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {false, {}, {}, true});   // right-click: Settings and close (its controls are only worked in the window)
    BuildUi();

    // Auto-height, same convention as every other floating window in this
    // app - see TxMicWizardWindow's own identical remarks.
    QSettings settings;
    if (settings.contains("rxEqWizardWindow/pos")) move(settings.value("rxEqWizardWindow/pos").toPoint());
    resize(std::clamp(settings.value("rxEqWizardWindow/width", 640).toInt(), 640, 1100), height());
    _scrollFit->Fit();
}

void RxEqWizardWindow::closeEvent(QCloseEvent* event) {
    SaveAutoHeightGeometry(this, "rxEqWizardWindow");
    // Hide-not-destroy, same as every other floating window in this app.
    event->ignore();
    hide();
}

void RxEqWizardWindow::BuildUi() {
    setWindowTitle("Transmission One SDR RX EQ Wizard");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(12);

    _introLabel = new QLabel(
        "Plays a short test tone through your CURRENT speakers/headphones, one frequency band at a time, "
        "and measures what your microphone actually hears - like a home-theater receiver's own room-correction "
        "wizard. Place the mic where you normally listen and keep the room quiet. Starting a calibration resets "
        "RX1's Graphic EQ to flat and mutes RX1's volume for the duration (restored automatically once it "
        "finishes) so the measurement is clean, but the SUGGESTED shape below still only ever gets applied when "
        "you click Apply - Apply also switches RX1's Graphic EQ ON, since a calibrated curve you just asked for "
        "is no use left switched off, and copies the same curve to RX2's Graphic EQ too. Only the RX1/RX2 Graphic "
        "EQs are touched, never any radio/TX setting.",
        central);
    _introLabel->setWordWrap(true);
    _introLabel->setStyleSheet("color: #9a9ca3;");
    layout->addWidget(_introLabel);

    auto* startRow = new QWidget(central);
    auto* startLayout = new QHBoxLayout(startRow);
    startLayout->setContentsMargins(0, 0, 0, 0);
    _startButton = new QPushButton("Start Calibration", startRow);
    connect(_startButton, &QPushButton::clicked, this, &RxEqWizardWindow::OnStartClicked);
    startLayout->addWidget(_startButton);
    _bandProgress = new QProgressBar(startRow);
    _bandProgress->setRange(0, static_cast<int>(kRxEqFrequenciesHz.size()));
    _bandProgress->setValue(0);
    _bandProgress->setTextVisible(false);
    startLayout->addWidget(_bandProgress, 1);
    layout->addWidget(startRow);

    _statusLabel = new QLabel(central);
    _statusLabel->setStyleSheet("color: #9a9ca3;");
    layout->addWidget(_statusLabel);

    // Results group - hidden until a real calibration has actually
    // finished, so an empty/zeroed preview can never be mistaken for a
    // real result.
    _resultsGroup = new QWidget(central);
    auto* resultsLayout = new QVBoxLayout(_resultsGroup);
    resultsLayout->setContentsMargins(0, 0, 0, 0);

    auto* eqGroup = new QGroupBox("RX1 Graphic EQ (suggested shape)", _resultsGroup);
    auto* eqGroupLayout = new QVBoxLayout(eqGroup);
    auto* eqHeaderRow = new QWidget(eqGroup);
    auto* eqHeaderLayout = new QHBoxLayout(eqHeaderRow);
    eqHeaderLayout->setContentsMargins(0, 0, 0, 0);
    _applyEqCheck = new QCheckBox("Apply", eqHeaderRow);
    _applyEqCheck->setChecked(true);
    eqHeaderLayout->addWidget(_applyEqCheck);
    eqHeaderLayout->addStretch(1);
    eqGroupLayout->addWidget(eqHeaderRow);
    // Reuses the SAME EqCurveWidget the real RX1 Graphic EQ settings tab
    // uses - fed by hidden spinboxes holding only the SUGGESTED values,
    // never the real ones, same "zero risk of touching live settings"
    // preview approach as TxMicWizardWindow's own EQ preview.
    _eqPreviewCurve = new EqCurveWidget(eqGroup);
    std::vector<double> rxEqFreqs(kRxEqFrequenciesHz.begin(), kRxEqFrequenciesHz.end());
    _eqPreviewCurve->SetFrequencies(rxEqFreqs);
    _eqPreviewCurve->setMinimumHeight(180);
    eqGroupLayout->addWidget(_eqPreviewCurve);
    _eqPreviewPreampSpin = new QDoubleSpinBox(eqGroup);
    _eqPreviewPreampSpin->setVisible(false);
    _eqPreviewPreampSpin->setValue(0.0);
    _eqPreviewCurve->SetPreampSpin(_eqPreviewPreampSpin);
    _eqPreviewSpins.clear();
    for (size_t i = 0; i < kRxEqFrequenciesHz.size(); i++) {
        auto* spin = new QDoubleSpinBox(eqGroup);
        spin->setVisible(false);
        spin->setRange(-20.0, 20.0);
        _eqPreviewSpins.push_back(spin);
    }
    _eqPreviewCurve->SetGainSpins(_eqPreviewSpins);
    resultsLayout->addWidget(eqGroup);

    _resultsGroup->setVisible(false);
    layout->addWidget(_resultsGroup, 1);
    layout->addStretch(1);

    auto* buttonRow = new QWidget(central);
    auto* buttonLayout = new QHBoxLayout(buttonRow);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    buttonLayout->addStretch(1);
    _resetButton = new QPushButton("Reset to default", buttonRow);
    connect(_resetButton, &QPushButton::clicked, this, &RxEqWizardWindow::OnResetClicked);
    buttonLayout->addWidget(_resetButton);
    _applyButton = new QPushButton("Apply", buttonRow);
    _applyButton->setEnabled(false);
    connect(_applyButton, &QPushButton::clicked, this, &RxEqWizardWindow::OnApplyClicked);
    buttonLayout->addWidget(_applyButton);
    _closeButton = new QPushButton("Close", buttonRow);
    connect(_closeButton, &QPushButton::clicked, this, &RxEqWizardWindow::close);
    buttonLayout->addWidget(_closeButton);
    layout->addWidget(buttonRow);

    _applyStatusLabel = new QLabel(central);
    _applyStatusLabel->setStyleSheet("color: #2ecc71; font-weight: 600;");
    _applyStatusLabel->setAlignment(Qt::AlignRight);
    layout->addWidget(_applyStatusLabel);

    _scrollFit = new ScrollFit(this, central);
}

void RxEqWizardWindow::OnStartClicked() { _mainWindow->StartRxEqCalibration(); }

void RxEqWizardWindow::OnCalibrationStarted() {
    _startButton->setEnabled(false);
    _startButton->setText("Calibrating...");
    _bandProgress->setValue(0);
    _statusLabel->setText("Starting...");
    _applyStatusLabel->clear();
}

void RxEqWizardWindow::OnBandStarted(int bandIndex, int bandCount, double frequencyHz) {
    _bandProgress->setValue(bandIndex - 1);
    QString freqText = frequencyHz >= 1000 ? QString("%1 kHz").arg(frequencyHz / 1000.0) : QString("%1 Hz").arg(frequencyHz);
    _statusLabel->setText(QString("Testing %1 (%2 of %3)...").arg(freqText).arg(bandIndex).arg(bandCount));
}

void RxEqWizardWindow::OnCalibrationFinished(const std::vector<double>& suggestedGainsDb, const std::vector<double>& currentGainsDb) {
    _lastSuggestedGainsDb = suggestedGainsDb;
    _hasResult = true;

    _startButton->setEnabled(true);
    _startButton->setText("Calibrate Again");
    _bandProgress->setValue(static_cast<int>(kRxEqFrequenciesHz.size()));
    _statusLabel->setText("Done.");

    for (size_t i = 0; i < _eqPreviewSpins.size() && i < suggestedGainsDb.size(); i++) {
        _eqPreviewSpins[i]->setValue(suggestedGainsDb[i]);
    }
    (void)currentGainsDb; // no per-band Current/Suggested text rows - the graph alone shows the suggested shape, same simplification TxMicWizardWindow's own EQ preview already uses

    _resultsGroup->setVisible(true);
    _applyButton->setEnabled(true);
    _scrollFit->Fit();
}

void RxEqWizardWindow::OnCalibrationFailed(const QString& reason) {
    _startButton->setEnabled(true);
    _startButton->setText("Start Calibration");
    _bandProgress->setValue(0);
    _statusLabel->setText(QString("Calibration failed: %1").arg(reason));
    // Deliberately does NOT touch _resultsGroup/_hasResult - an earlier
    // successful result (if any) must stay visible/applicable exactly as
    // it was, not be replaced by this failure.
}

void RxEqWizardWindow::OnResetClicked() {
    _mainWindow->ResetRxEqToDefault();
    for (auto* spin : _eqPreviewSpins) spin->setValue(0.0);
    _hasResult = false;
    _applyButton->setEnabled(false);
    _applyStatusLabel->setText("Reset - every band of both receivers' Graphic EQ is back to 0 dB and the equalisers are off.");
}

void RxEqWizardWindow::OnApplyClicked() {
    if (!_hasResult || !_applyEqCheck->isChecked()) {
        _applyStatusLabel->setText("Nothing selected to apply - check Apply above first");
        return;
    }
    _mainWindow->ApplyRxEqWizardSuggestion(_lastSuggestedGainsDb);
    _applyButton->setEnabled(false);
    // Same "explicit confirmation line, not just a dimmed button" fix as
    // TxMicWizardWindow's own OnApplyClicked - see its own remarks for the
    // real feedback gap this avoids.
    _applyStatusLabel->setText("Applied - see Settings > Receive > RX1 / RX2 Graphic EQ for the live values.");
}

} // namespace hl2::gui
