#include "atr1000_window.hpp"
#include "window_options_menu.hpp"
#include "hud_options_menu.hpp"
#include <QMenu>

#include <QCloseEvent>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>
#include <QWidget>

#include "auto_height_window.hpp"
#include "hl2/hardware/atr1000_controller.hpp"
#include "main_window.hpp"
#include "meter_widget.hpp"
#include "readout_boards.hpp"
#include <QTimer>
#include "theme.hpp"

namespace hl2::gui {

Atr1000Window::Atr1000Window(MainWindow* mainWindow, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {false, {}, {}, true, {}, {},
        [this](QMenu& menu) { if (_board) _board->AddLookMenu(menu); }});   // right-click: close, and the look (the Tune button is only worked in the window)
    OfferHudInOptionsMenu(this, "atr1000");
    BuildUi();

    // Auto-height, 2026-09-06 - see auto_height_window.hpp's own remarks.
    EnableAutoHeight(this, "atr1000Window");

    // Force an immediate refresh from whatever real state the controller
    // already has - it may have connected/received a tuner_meter push
    // before this window existed (SettingsWindow's own checkbox is what
    // actually drives Connect(), independent of this window - see
    // SettingsWindow::BuildAtr1000Tab's own remarks). Same reasoning as
    // AmplifierWindow/AntennaSwitchWindow's own constructors.
    if (auto* atr = _mainWindow->Atr1000()) {
        _mainWindow->OnAtr1000ConnectionChanged(atr->IsConnected());
        _mainWindow->OnAtr1000MeterUpdated();
        _mainWindow->OnAtr1000TuneStateChanged();
    }
}

void Atr1000Window::closeEvent(QCloseEvent* event) {
    SaveAutoHeightGeometry(this, "atr1000Window");
    event->ignore();
    hide();
}

void Atr1000Window::BuildUi() {
    setWindowTitle("Transmission One SDR ATR-1000 Tuner");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(360, 320);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    // Link status - the local ATR_Control.exe WebSocket connection itself,
    // deliberately distinct from any radio-connection status this app
    // already shows elsewhere (see this window's own header remarks).
    _mainWindow->_atr1000StatusLabel = new QLabel("ATR_Control.exe: Not connected", central);
    layout->addWidget(_mainWindow->_atr1000StatusLabel);

    // MeterWidget - same native decimal-range/style-picker widget as every
    // other meter surface in this app (see AmplifierWindow's own remarks
    // on why plain QProgressBar isn't used here either).
    auto* meterForm = new QFormLayout();
    _mainWindow->_atr1000PowerBar = new MeterWidget(central);
    _mainWindow->_atr1000PowerBar->SetLabel("Tuner Forward Power");
    _mainWindow->_atr1000PowerBar->SetKind(MeterKind::Power);
    // No confirmed real hardware spec for the ATR-1000's own forward-power
    // range - 0-200W matches AmplifierWindow's own Juma PA100D range as a
    // reasonable placeholder ceiling (a barefoot/low-power HF station is
    // well within it); revisit if the real ATR-1000 spec turns out lower.
    _mainWindow->_atr1000PowerBar->SetRange(0.0, 200.0);
    _mainWindow->_atr1000PowerBar->SetValueFormat("%.0f W");
    meterForm->addRow(_mainWindow->_atr1000PowerBar);

    _mainWindow->_atr1000SwrBar = new MeterWidget(central);
    _mainWindow->_atr1000SwrBar->SetLabel("Tuner SWR");
    _mainWindow->_atr1000SwrBar->SetKind(MeterKind::Swr);
    _mainWindow->_atr1000SwrBar->SetRange(1.0, 3.0);
    // Two decimal places - matches the vendor's own web UI formatting
    // (formatSwrTwoDecimals), not AmplifierWindow's own one-decimal choice.
    _mainWindow->_atr1000SwrBar->SetValueFormat("%.2f:1");
    _mainWindow->_atr1000SwrBar->SetValue(1.0);
    meterForm->addRow(_mainWindow->_atr1000SwrBar);
    layout->addLayout(meterForm);

    // The drawn looks (gauges, big readout) read the same two meters, so they always agree with the classic bars.
    _board = new AtrBoard(central);
    _board->source = [mw = _mainWindow] {
        AtrReading r;
        r.connected = mw->_atr1000TuneButton->isEnabled() || mw->_atr1000AbortButton->isEnabled();
        r.tuning = mw->_atr1000AbortButton->isEnabled();
        r.watts = mw->_atr1000PowerBar->Value();
        r.wattsMax = mw->_atr1000PowerBar->Max();
        r.swr = mw->_atr1000SwrBar->Value();
        r.swrMax = mw->_atr1000SwrBar->Max();
        return r;
    };
    layout->addWidget(_board, 1);
    const auto applyLook = [this, meterForm, central] {
        const bool classic = _board->Look() == 0;
        _board->setVisible(!classic);
        _mainWindow->_atr1000PowerBar->setVisible(classic);
        _mainWindow->_atr1000SwrBar->setVisible(classic);
    };
    _board->lookChanged = applyLook;
    auto* tick = new QTimer(_board);
    connect(tick, &QTimer::timeout, _board, [this] { if (_board->isVisible()) _board->Refresh(); });
    tick->start(200);

    auto* buttonRow = new QWidget(central);
    auto* buttonLayout = new QHBoxLayout(buttonRow);
    buttonLayout->setContentsMargins(0, 0, 0, 0);

    _mainWindow->_atr1000TuneButton = new QPushButton("Tune", central);
    _mainWindow->_atr1000TuneButton->setProperty("accent", "green");
    _mainWindow->_atr1000TuneButton->setEnabled(false);
    connect(_mainWindow->_atr1000TuneButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] {
        if (mw->Atr1000()) mw->Atr1000()->StartTune();
    });
    buttonLayout->addWidget(_mainWindow->_atr1000TuneButton);

    _mainWindow->_atr1000AbortButton = new QPushButton("Abort", central);
    _mainWindow->_atr1000AbortButton->setProperty("accent", "amber");
    _mainWindow->_atr1000AbortButton->setEnabled(false); // only enabled while CurrentTuneState().Running is true - see OnAtr1000TuneStateChanged
    connect(_mainWindow->_atr1000AbortButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] {
        if (mw->Atr1000()) mw->Atr1000()->StopTune();
    });
    buttonLayout->addWidget(_mainWindow->_atr1000AbortButton);

    layout->addWidget(buttonRow);
    layout->addStretch();
    applyLook();

    setCentralWidget(central);
}

} // namespace hl2::gui
