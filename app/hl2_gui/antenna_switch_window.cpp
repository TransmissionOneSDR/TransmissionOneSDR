#include "antenna_switch_window.hpp"
#include "window_options_menu.hpp"

#include <QAction>
#include <QCheckBox>
#include <QMenu>
#include <QCloseEvent>
#include <QLabel>
#include <QLineEdit>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include "auto_height_window.hpp"
#include "hl2/hardware/antenna_switch_controller.hpp"
#include "main_window.hpp"
#include "readout_boards.hpp"
#include "theme.hpp"

namespace hl2::gui {

AntennaSwitchWindow::AntennaSwitchWindow(MainWindow* mainWindow, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow) {
    // Right-click: nothing here switches an antenna (the ports and Auto are only worked with their own buttons).
    WindowOptionsSpec menuSpec;
    menuSpec.extra = [this](QMenu& menu) {
        QAction* settings = menu.addAction("Antenna switch settings (address and options)...");
        connect(settings, &QAction::triggered, this, [this] { _mainWindow->ShowAntennaSwitchSettings(); });
        if (_board) _board->AddLookMenu(menu);
    };
    EnableWindowOptionsMenu(this, menuSpec);
    OfferHudInOptionsMenu(this, "antenna");
    BuildUi();

    // Auto-height, 2026-09-06 - see auto_height_window.hpp's own remarks.
    EnableAutoHeight(this, "antennaSwitchWindow");

    // Force an immediate refresh from whatever real state the controller
    // already has - it may have connected/reported state before this
    // window existed (the Settings tab's own Connect button works
    // regardless of this window). Called directly (not via the signals
    // that normally drive these) since BuildUi() above has already
    // assigned every widget pointer these read - see this class's own
    // header remarks on why this ordering is safe.
    if (auto* ant = _mainWindow->AntennaSwitch()) {
        _mainWindow->OnAntennaSwitchConnectionChanged(ant->IsConnected());
        _mainWindow->OnAntennaSwitchStateUpdated();
    }
}

void AntennaSwitchWindow::closeEvent(QCloseEvent* event) {
    SaveAutoHeightGeometry(this, "antennaSwitchWindow");
    event->ignore();
    hide();
}

void AntennaSwitchWindow::BuildUi() {
    setWindowTitle("Transmission One SDR Antenna Switch");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(360, 420);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    _mainWindow->_antennaSwitchStatusLabel = new QLabel("Not connected", central);
    layout->addWidget(_mainWindow->_antennaSwitchStatusLabel);

    _mainWindow->_antennaSwitchAutoCheck = new QCheckBox("Auto (band-follow)", central);
    _mainWindow->_antennaSwitchAutoCheck->setEnabled(false);
    connect(_mainWindow->_antennaSwitchAutoCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool checked) {
        if (mw->AntennaSwitch() && !mw->AntennaSwitch()->SetAuto(checked)) {
            mw->ShowAntennaLockedMessage();
            mw->OnAntennaSwitchStateUpdated();   // put the tick back as the switch really has it
        }
    });
    layout->addWidget(_mainWindow->_antennaSwitchAutoCheck);

    // Rebuilt to match the device's own reported port count - see
    // MainWindow::RebuildAntennaPortButtons's own remarks.
    _mainWindow->_antennaPortButtonsContainer = new QWidget(central);
    _mainWindow->_antennaPortButtonsLayout = new QVBoxLayout(_mainWindow->_antennaPortButtonsContainer);
    layout->addWidget(_mainWindow->_antennaPortButtonsContainer);

    // The drawn looks (port tiles, ladder) show the same ports as the buttons and a click does what the button's click does.
    _board = new PortBoard(central);
    _board->source = [mw = _mainWindow] {
        std::vector<PortTile> tiles;
        const auto* ant = mw->AntennaSwitch();
        if (!ant) return tiles;
        const auto& s = ant->Current();
        const QString freq = mw->_frequencyEdit ? mw->_frequencyEdit->text() : QString();
        for (size_t i = 0; i < s.States.size(); ++i) {
            PortTile t;
            t.name = mw->AntennaPortDisplayName(static_cast<int>(i), i < s.Names.size() ? s.Names[i] : QString());
            t.band = i < s.Bands.size() && !s.Bands[i].isEmpty() ? s.Bands[i] : QString("---");
            t.active = s.States[i];
            t.frequency = t.active ? freq : QString();
            t.enabled = ant->IsConnected() && !mw->AnyTransmitActive();
            tiles.push_back(t);
        }
        return tiles;
    };
    _board->clicked = [mw = _mainWindow](int index) {
        if (mw->AntennaSwitch() && !mw->AntennaSwitch()->SelectAntenna(index)) mw->ShowAntennaLockedMessage();
        mw->OnAntennaSwitchStateUpdated();
    };
    _board->rename = [mw = _mainWindow](int index) { mw->RenameAntennaPort(index); };
    const auto applyLook = [this] {
        const bool classic = _board->Look() == 0;
        _board->setVisible(!classic);
        _mainWindow->_antennaPortButtonsContainer->setVisible(classic);
    };
    _board->lookChanged = applyLook;
    applyLook();
    auto* tick = new QTimer(_board);
    connect(tick, &QTimer::timeout, _board, [this] { if (_board->isVisible()) _board->Refresh(); });
    tick->start(400);

    _mainWindow->_antennaSwitchWifiLabel = new QLabel(central);
    layout->addWidget(_mainWindow->_antennaSwitchWifiLabel);
    layout->addStretch();

    setCentralWidget(central);
}

} // namespace hl2::gui
