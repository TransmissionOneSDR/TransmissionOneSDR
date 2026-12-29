#pragma once

#include <QMainWindow>

class QCloseEvent;
class QShowEvent;
class QWidget;

// GUI-parity Phase 2 (2026-08-13) - RX
// Meters window: per-receiver meters beyond the S-meter at the top of the
// main window, plus a copy of that S-meter in the Classic layout
// (2026-12-23). Built from real WDSP RXA
// meters (RxaMeterType: AdcPk/AdcAv/AgcGain/AgcPk/AgcAv - see
// wdsp_channel.hpp) that had no UI anywhere in this app before this port.
//
// Same lazy/null-guarded pattern as TxMetersWindow - see that class's own
// header remarks.
namespace hl2::gui {

class MeterWidget;
class MainWindow;
class RxBoard;

class RxMetersWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit RxMetersWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    ~RxMetersWindow() override;
    RxMetersWindow(const RxMetersWindow&) = delete;
    RxMetersWindow& operator=(const RxMetersWindow&) = delete;

    /// The row at the bottom that holds custom meter groups shown inside this window (empty and hidden until one is).
    [[nodiscard]] QWidget* CustomDockHost() const { return _customDock; }
    [[nodiscard]] MeterWidget* AdcAverageMeter() const { return _adcAverageMeter; }
    [[nodiscard]] MeterWidget* AdcPeakMeter() const { return _adcPeakMeter; }
    [[nodiscard]] MeterWidget* AgcGainMeter() const { return _agcGainMeter; }
    [[nodiscard]] MeterWidget* AgcAverageMeter() const { return _agcAverageMeter; }
    [[nodiscard]] MeterWidget* AgcPeakMeter() const { return _agcPeakMeter; }

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void BuildUi();
    void ApplyMeterLook();   // the separate meters, or the board in the chosen layout
    void FollowSignal();     // copies the chosen receiver's S-meter into the one here
    RxBoard* _board = nullptr;

    MainWindow* _mainWindow; // not owned

    MeterWidget* _signalMeter = nullptr;
    MeterWidget* _adcAverageMeter = nullptr;
    MeterWidget* _adcPeakMeter = nullptr;
    MeterWidget* _agcGainMeter = nullptr;
    MeterWidget* _agcAverageMeter = nullptr;
    MeterWidget* _agcPeakMeter = nullptr;
    QWidget* _customDock = nullptr;
};

} // namespace hl2::gui
