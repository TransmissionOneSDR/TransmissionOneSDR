#pragma once

#include <QMainWindow>

class QCloseEvent;

// Small floating window (2026-08-13) for the Juma PA100D amplifier's live
// operational controls, same "opt-in floating window, setup stays in
// SettingsWindow" split as AntennaSwitchWindow - see that class's own
// header remarks for the full reasoning (identical here, just for the
// Juma PA100D amplifier instead of the ESP32 antenna switch). Fwd
// Power/SWR/Temp/Volts/Current/Fan meters stay inside this window - not
// merged into TxMetersWindow, which is TX-chain-audio meters only.
namespace hl2::gui {

class MainWindow;
class AmpBoard;

class AmplifierWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit AmplifierWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    AmplifierWindow(const AmplifierWindow&) = delete;
    AmplifierWindow& operator=(const AmplifierWindow&) = delete;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();
    void ApplyLook();   // the classic panel, or the chosen drawn layout
    QWidget* _classic = nullptr;
    AmpBoard* _board = nullptr;

    MainWindow* _mainWindow; // not owned
};

} // namespace hl2::gui
