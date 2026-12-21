#pragma once

#include <QMainWindow>

class QCloseEvent;

// Antenna Rotator floating window, 2026-09-28 (user: "next up is a
// floating window for an antenna rotator", protocol/UI picked from
// suggestions: Yaesu GS-232B, both a compass dial and a plain numeric
// readout, independently toggleable so the operator can show either,
// both, or neither). Same hide-not-close/lazily-constructed/opt-in-via-
// Settings-checkbox pattern as AmplifierWindow (see its own header
// remarks for the template this class follows) - external, optional
// hardware, not a general-purpose utility window, so it lives behind
// Settings > Devices > External Devices' own "Show Rotator panel" checkbox rather
// than a View menu entry (matches this app's own established
// hardware-panel convention, e.g. Amplifier/Antenna Switch/ATR-1000).
namespace hl2::gui {

class MainWindow;

class RotatorWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit RotatorWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    RotatorWindow(const RotatorWindow&) = delete;
    RotatorWindow& operator=(const RotatorWindow&) = delete;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();

    MainWindow* _mainWindow; // not owned
};

} // namespace hl2::gui
