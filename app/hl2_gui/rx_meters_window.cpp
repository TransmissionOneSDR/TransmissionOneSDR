#include "rx_meters_window.hpp"
#include "rx_board.hpp"
#include "window_options_menu.hpp"
#include "hud_options_menu.hpp"
#include <QMenu>

#include <QComboBox>
#include <QCloseEvent>
#include <QVBoxLayout>
#include <QWidget>
#include <QFormLayout>
#include <QLineEdit>
#include <QSettings>
#include <QShowEvent>
#include <QTimer>
#include <QWidget>

#include "auto_height_window.hpp"
#include "main_window.hpp"
#include "meter_widget.hpp"
#include "receiver_panel.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {
// real reference meter scales, 2026-08-13 - ported directly from a local
// a known-good reference implementation clone's own MeterManager.cs ScaleCalibration
// data (real clone read this session). ADC Average/Peak (AddADCBar) is
// a known-good reference implementation's own only meter actually labeled dBFS, real range -120..0dBFS -
// distinct from AGC Average/Peak (AddAGCBar), which uses a real dB range
// centered on 0 (-125..+125dB), NOT dBFS despite both reading similar
// live values - these are genuinely different scales in real reference, not
// the same "RX level" family the earlier -140..0dBFS guess assumed.
MeterWidget* MakeAdcMeter(QWidget* parent, const QString& label) {
    auto* m = new MeterWidget(parent);
    m->SetLabel(label);
    m->SetRange(-120.0, 0.0);
    m->SetKind(MeterKind::Adc);
    m->SetValueFormat("%.0f dBFS");
    return m;
}
MeterWidget* MakeAgcLevelMeter(QWidget* parent, const QString& label) {
    auto* m = new MeterWidget(parent);
    m->SetLabel(label);
    m->SetRange(-125.0, 125.0);
    m->SetKind(MeterKind::Agc);
    m->SetValueFormat("%.0f dB");
    return m;
}
} // namespace

RxMetersWindow::RxMetersWindow(MainWindow* mainWindow, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {false, {}, {{"Meter style", [this]() -> QWidget* { return _mainWindow->_meterStyleCombo; }}}, true, {}, {MeterLookLink()},
        [this](QMenu& menu) {
            AddRxMeterLookMenu(menu, [this] { ApplyMeterLook(); });
        }});   // right-click options
    OfferHudInOptionsMenu(this, "rxmeters");
    BuildUi();

    // Auto-height, 2026-09-06 - see auto_height_window.hpp's own remarks.
    EnableAutoHeight(this, "rxMetersWindow");
}

RxMetersWindow::~RxMetersWindow() { SetRxBoardSource({}); }

void RxMetersWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    ApplyMeterLook();   // it may have been changed on the HUD
}

void RxMetersWindow::ApplyMeterLook() {
    const bool classic = SavedRxMeterLook() == RxMeterLook::Classic;
    for (MeterWidget* meter : {_signalMeter, _adcAverageMeter, _adcPeakMeter, _agcGainMeter, _agcAverageMeter, _agcPeakMeter}) meter->setVisible(classic);
    _board->setVisible(!classic);
    if (!classic) _board->FitHeight();
    _board->update();
    if (!isVisible()) return;
    QTimer::singleShot(0, this, [this] {
        centralWidget()->layout()->activate();
        resize(width(), sizeHint().height());
    });
}

void RxMetersWindow::FollowSignal() {
    if (!_signalMeter->isVisible()) return;
    const bool rx2 = SavedRxMeterReceiver() == 2;
    _signalMeter->SetLabel(rx2 ? "Signal RX2" : "Signal RX1");
    if (const MeterWidget* source = rx2 ? _mainWindow->_sMeterBar2 : _mainWindow->_sMeterBar) _signalMeter->SetValue(source->Value());
}

void RxMetersWindow::closeEvent(QCloseEvent* event) {
    SaveAutoHeightGeometry(this, "rxMetersWindow");
    // "shown" persisted in MainWindow's own destructor, not here - see its
    // own remarks (this closeEvent also fires on whole-app quit, not just
    // a user closing this one window).
    event->ignore();
    hide();
}

void RxMetersWindow::BuildUi() {
    setWindowTitle("Transmission One SDR RX Meters");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(340, 300);

    auto* central = new QWidget(this);
    auto* form = new QFormLayout(central);

    // Real bug fix, 2026-08-21 (user: "remove the following duplicate
    // headings in white") - see TxMetersWindow::BuildUi's own identical
    // fix/remarks: every meter already carries its own internal label via
    // SetLabel, so the second label string passed to addRow just showed
    // each name twice (once as a plain QFormLayout heading, once as the
    // MeterWidget's own painted label).
    _signalMeter = new MeterWidget(central);
    _signalMeter->SetLabel("Signal RX1");
    _signalMeter->SetKind(MeterKind::Signal);
    _signalMeter->SetRange(-133.0, -13.0);   // as the S-meter at the top of the main window
    _signalMeter->SetValueFormatter([this](double dbm) {
        double mhz = _mainWindow->CurrentFrequencyMhz();
        if (SavedRxMeterReceiver() == 2 && _mainWindow->_frequencyEdit2) mhz = _mainWindow->_frequencyEdit2->text().toDouble();
        return FormatSMeterReading(dbm, mhz >= 30.0);
    });
    _signalMeter->SetValue(-133.0);
    _signalMeter->setToolTip("<qt>Signal strength in S units. Right-click the window to choose RX1 or RX2.</qt>");
    form->addRow(_signalMeter);
    auto* follow = new QTimer(this);
    follow->setInterval(60);
    connect(follow, &QTimer::timeout, this, [this] { FollowSignal(); });
    follow->start();

    _adcAverageMeter = MakeAdcMeter(central, "ADC Avg");
    form->addRow(_adcAverageMeter);

    _adcPeakMeter = MakeAdcMeter(central, "ADC Pk");
    form->addRow(_adcPeakMeter);

    _agcGainMeter = new MeterWidget(central);
    _agcGainMeter->SetLabel("AGC Gain");
    _agcGainMeter->SetKind(MeterKind::Agc);
    _agcGainMeter->SetRange(-50.0, 125.0); // real reference AddAGCGainBar range - floor -50dB confirmed
    _agcGainMeter->SetValueFormat("%.0f dB");
    form->addRow(_agcGainMeter);

    _agcAverageMeter = MakeAgcLevelMeter(central, "AGC Avg");
    form->addRow(_agcAverageMeter);

    _agcPeakMeter = MakeAgcLevelMeter(central, "AGC Pk");
    form->addRow(_agcPeakMeter);

    _board = new RxBoard(central);
    _board->SetFollowWidth(true);
    _board->setMinimumWidth(220);
    form->addRow(_board);
    SetRxBoardSource([this] {
        RxBoardData d;
        d.receiver = SavedRxMeterReceiver();
        const MeterWidget* signal = d.receiver == 2 ? _mainWindow->_sMeterBar2 : _mainWindow->_sMeterBar;
        if (signal) d.signalDbm = signal->Value();
        if (_mainWindow->_rxAudioMeter) d.audioDb = _mainWindow->_rxAudioMeter->Value();
        d.adcPeak = _adcPeakMeter->Value();
        d.adcAvg = _adcAverageMeter->Value();
        d.agcGain = _agcGainMeter->Value();
        d.agcAvg = _agcAverageMeter->Value();
        d.agcPeak = _agcPeakMeter->Value();
        return d;
    });
    // The row where custom meter groups set to "Inside the RX Meters window" are shown (Settings > Display > Custom Meters); hidden while empty.
    _customDock = new QWidget(central);
    auto* dockLayout = new QVBoxLayout(_customDock);
    dockLayout->setContentsMargins(0, 4, 0, 0);
    _customDock->setVisible(false);
    form->addRow(_customDock);

    setCentralWidget(central);
    ApplyMeterLook();
}

} // namespace hl2::gui
