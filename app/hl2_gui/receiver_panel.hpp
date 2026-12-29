#pragma once

#include <QGroupBox>
#include <QString>

// GUI-parity Phase 2 (2026-08-13) - ReceiverPanel/ReceiversHost: a
// UserControl embedded DIRECTLY in the main
// window's central layout, not a
// popout window or dock. Holds Mode/Band/Frequency/Split/Quick-Split/AGC
// (mode+advanced)/Auto AGC/Squelch/Notch/NR/NR2/SNB/AM-SAM (sideband/fade
// leveler/DC Block)/AM Squelch/S-meter - i.e. today's old "Receive" dock's
// content MINUS RX Graphic EQ (moved to SettingsWindow) MINUS Auto
// Attenuate (moved to SettingsWindow). Step Attenuate (the real widget) and
// Compressor Gain (a live mirror of SettingsWindow's own
// _compressorGainSpin, same mechanism as _enabledMirrors below) were added
// to BuildUiRx1's own form 2026-09-13, moved here from the since-removed
// Quick Controls group (RX1's own BuildUiRx1 only, not BuildUiRx2). AF
// Volume stays elsewhere (MainWindow's own top bar as of 2026-09-13,
// alongside Mic Gain).
// DC Block and AM Squelch are KEPT here as real CPP23-only extras
// - see this session's own plan (the project plan) for why
// those are worth having, not omissions worth copying.
//
// A plain QGroupBox subclass (not a bespoke QWidget+QFormLayout pair) - the
// existing kFluentStyleSheet already themes QGroupBox exactly like the
// app's own card panels (see theme.hpp), so this class only needs to BE one,
// titled "Receive", with a QFormLayout inside. All the actual widget
// construction/wiring lives in BuildUi() (receiver_panel.cpp) rather than
// here, same file-split convention as every other class in this directory.
//
// Every widget this class builds is still a MainWindow member (e.g.
// MainWindow::_rxModeCombo) and every connect() still targets MainWindow's
// own existing private slots (OnRxModeChanged, OnAgcSettingsChanged, ...) -
// see MainWindow's own friend-class remarks (main_window.hpp) for why: this
// is a pure "which container owns the widget" reorganization, not a rewrite
// of what changing a control actually does. TX audio is frozen; nothing
// under src/hl2 or include/hl2 changes for this port.
namespace hl2::gui {

class MainWindow;

// Real reference S-meter conversion (dBm -> "S9+20" style text) - see
// FormatSMeterReading's own definition remarks (receiver_panel.cpp) for the
// real reference implementation this was ported from. Declared here (not
// kept anonymous-namespace-local to receiver_panel.cpp) so TouchConsoleWindow's
// own signal meter can read the exact same S-unit scale RX1/RX2 use, rather
// than a second hand-maintained copy of the threshold table.
QString FormatSMeterReading(double dbm, bool aboveS9Frequency);

class ReceiverPanel : public QGroupBox {
    Q_OBJECT

public:
    // isRx2, 2026-08-13 (RX2 - a real second receiver, see
    // the project plan) - when true, builds the RX2 hand-
    // duplicated widget set (BuildUiRx2, MainWindow::_rxModeCombo2 etc.)
    // instead of the original RX1 one (BuildUiRx1). Matches the VAC1/VAC2
    // "hand-duplicate for exactly two real instances" precedent already
    // established in this project (see MainWindow::_vac2EnabledCheck's own
    // remarks) - a distinct second builder method, not a generic per-index
    // refactor of every widget line.
    explicit ReceiverPanel(MainWindow* mainWindow, bool isRx2 = false, QWidget* parent = nullptr);

    ReceiverPanel(const ReceiverPanel&) = delete;
    ReceiverPanel& operator=(const ReceiverPanel&) = delete;

private:
    void BuildUi();
    void BuildUiRx1();
    void BuildUiRx2();

    MainWindow* _mainWindow; // not owned - see MainWindow's own friend-class remarks
    bool _isRx2;
};

} // namespace hl2::gui
