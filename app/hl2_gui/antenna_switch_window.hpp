#pragma once

#include <QMainWindow>

class QCloseEvent;
namespace hl2::gui { class PortBoard; }

// Small floating window (2026-08-13) for the ESP32 antenna switch's LIVE
// operational controls (status/Auto/port buttons/WiFi RSSI -
// what used to be the "Antenna Switch" dock's own main body), now an
// opt-in floating window instead of an always-on bottom dock - matches the
// standing rule that external hardware panels need a "Show panel" checkbox
// (see SettingsWindow's own "Show Antenna Switch panel" checkbox, the only
// way to open this window - there is deliberately no toolbar button for it,
// see main_window.cpp's own top-bar remarks).
//
// The IP/Connect SETUP fields stay in SettingsWindow's own "Antenna Switch"
// tab (unchanged from today) - this window is live-state-and-frequent-use
// only, matching the same "setup vs live operational control" split the
// old dock already had internally.
//
// Lazily constructed the first time the Settings checkbox is turned on
// (not at MainWindow startup) - see MainWindow::OnAntennaSwitchConnectionChanged/
// OnAntennaSwitchStateUpdated/RebuildAntennaPortButtons's own remarks
// (main_window.cpp) for how those existing slots null-guard this window's
// widgets so nothing crashes if a real antenna-switch state update arrives
// before this window has ever been constructed.
namespace hl2::gui {

class MainWindow;

class AntennaSwitchWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit AntennaSwitchWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    AntennaSwitchWindow(const AntennaSwitchWindow&) = delete;
    AntennaSwitchWindow& operator=(const AntennaSwitchWindow&) = delete;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();

    MainWindow* _mainWindow; // not owned
    PortBoard* _board = nullptr;
};

} // namespace hl2::gui
