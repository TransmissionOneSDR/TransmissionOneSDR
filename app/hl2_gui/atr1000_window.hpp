#pragma once

#include <QMainWindow>

class QCloseEvent;
namespace hl2::gui { class AtrBoard; }

// Small floating window (2026-08-31) for the Antuner ATR-1000 automatic
// antenna tuner's live SWR/forward-power readout and Tune/Abort controls -
// same "opt-in floating window, external hardware needs a Show ... panel
// checkbox" pattern as AntennaSwitchWindow/AmplifierWindow (see either
// class's own header remarks for the full reasoning, identical here).
//
// Talks to the vendor's own ATR_Control.exe bridge app over a local
// WebSocket (see hl2/hardware/atr1000_controller.hpp's own remarks for the
// full protocol) - NOT the tuner's own lower-level hardware protocol
// directly, and NOT the same measurement point as either of this app's
// other two SWR readings (the HL2 board's own onboard reflected-power ADC,
// or the Juma amplifier's own bridge/JumaStatus::Swr) - this is the
// tuner's own bridge reading, downstream of both, at/near the antenna. All
// three are meant to coexist as separate readings, never conflated.
//
// Minimal first version - deliberately does NOT surface tuner_relay/
// tuner_tune_mode/tuner_memory_status (real push events the vendor's own
// web UI also handles) - a live SWR/forward-power readout plus Tune/Abort
// covers the real ask; those three can be added later if actually needed.
//
// Lazily constructed the first time the Settings "Show ATR-1000 panel"
// checkbox is turned on (not at MainWindow startup) - same convention as
// AntennaSwitchWindow. See MainWindow::OnAtr1000ConnectionChanged/
// OnAtr1000MeterUpdated/OnAtr1000TuneStateChanged's own remarks
// (main_window.cpp) for how those slots null-guard this window's widgets
// so nothing crashes if a real controller signal arrives before this
// window has ever been constructed.
namespace hl2::gui {

class MainWindow;

class Atr1000Window : public QMainWindow {
    Q_OBJECT

public:
    explicit Atr1000Window(MainWindow* mainWindow, QWidget* parent = nullptr);

    Atr1000Window(const Atr1000Window&) = delete;
    Atr1000Window& operator=(const Atr1000Window&) = delete;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();

    MainWindow* _mainWindow; // not owned
    AtrBoard* _board = nullptr;
};

} // namespace hl2::gui
