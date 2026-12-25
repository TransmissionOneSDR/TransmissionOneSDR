#pragma once

#include <QMainWindow>

#include "hl2/wdsp/puresignal_control.hpp"

class QMenu;

class QCheckBox;
class QCloseEvent;
class QLabel;
class QString;
class QShowEvent;
class QHideEvent;
class QWidget;

// GUI-parity Phase 2 (2026-08-13) - TX
// Meters window. Pure read-only display, built from real WDSP TXA meters
// already available via TxChannel::GetMeter (see wdsp_tx_channel.hpp's own
// TxaMeterType enum) but never surfaced anywhere in this app's UI before -
// only Mic level (MicAv) had a bar, buried in the old Transmit dock. Mic
// level moves here too so every TX-chain meter lives in one place:
// Mic level, ALC, ALC
// Compression, CFC Compression, CFC Average, Compression, EQ, Leveler,
// Leveler Gain - i.e. every *Av/*Gain TxaMeterType this app's WDSP wrapper
// exposes except the Pk (instantaneous peak) variants and OutPk/OutAv
// (there's no real RF output-power sensor on this hardware to calibrate an
// "Out" meter against - see MainWindow::_amplifierSwrBar's own remarks on
// why SWR/power readings come from the Juma amp's own bridge instead).
//
// Lazily constructed on first toolbar click; MainWindow::OnMeterTimerTick
// null-guards every call into this window (see its own remarks) so nothing
// crashes/no DSP call is skipped if this window has never been opened -
// these are read-only meters, skipping a SetValue() call when the window
// doesn't exist yet has no effect on the TX chain itself.
namespace hl2::gui {

class AutoFitText;
class MeterWidget;
class MainWindow;
class SpectrumWidget;
class TxBoard;

class TxMetersWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit TxMetersWindow(MainWindow* mainWindow, QWidget* parent = nullptr);
    ~TxMetersWindow() override; // saves the floating TX spectrum panel's position if the app quits with it open

    TxMetersWindow(const TxMetersWindow&) = delete;
    TxMetersWindow& operator=(const TxMetersWindow&) = delete;

    /// The row at the bottom that holds custom meter groups shown inside this window (empty and hidden until one is).
    [[nodiscard]] QWidget* CustomDockHost() const { return _customDock; }
    [[nodiscard]] MeterWidget* MicMeter() const { return _micMeter; }
    [[nodiscard]] MeterWidget* AlcMeter() const { return _alcMeter; }
    [[nodiscard]] MeterWidget* AlcCompressionMeter() const { return _alcCompressionMeter; }
    [[nodiscard]] MeterWidget* CfcCompressionMeter() const { return _cfcCompressionMeter; }
    [[nodiscard]] MeterWidget* CfcAverageMeter() const { return _cfcAverageMeter; }
    [[nodiscard]] MeterWidget* CompressionMeter() const { return _compressionMeter; }
    [[nodiscard]] MeterWidget* EqMeter() const { return _eqMeter; }
    [[nodiscard]] MeterWidget* LevelerMeter() const { return _levelerMeter; }
    [[nodiscard]] MeterWidget* LevelerGainMeter() const { return _levelerGainMeter; }
    // Forward power, 2026-08-15 (user: "add a forward power meter into the
    // NN-SDR tx meters panel") - the one real HL2-hardware meter in this
    // window (every other meter here reads a WDSP TXA meter point; this one
    // reads the radio's own onboard forward-power ADC sensor instead - see
    // MainWindow::_forwardPowerPeakRaw's own remarks for the real
    // calibration formula and its sourcing).
    [[nodiscard]] MeterWidget* ForwardPowerMeter() const { return _forwardPowerMeter; }
    /// The small PureSignal state badge at the top of the meters (off / ready / learning / corrected / adjusting / over-drive / paused).
    void SetPureSignalState(hl2::wdsp::PsIndicator state);
    // SWR (Amp), 2026-08-15 (user: "an swr meter placed below the Forward
    // power"). Reads MainWindow::_amplifier->Current().Swr - the external
    // Juma amp's own bridge, downstream of the HL2's own RF output, only
    // available when that amp is connected. Reads 0.0 (below the
    // physically-possible 1.0 floor) when no amp is connected - deliberately
    // NOT 1.0, which would misleadingly look like a real "perfect match"
    // reading instead of "no measurement available."
    //
    // CORRECTED 2026-08-31: this label used to claim "the HL2 itself has NO
    // reflected-power sensor" - traced against real reference source that day
    // and confirmed WRONG (see hl2_native_swr.hpp's own remarks) - the HL2
    // DOES have its own onboard reflected-power ADC (RADDR=0x02/AIN2), just
    // never decoded in this app before now. See Hl2NativeSwrMeter() just
    // below for that genuinely separate, upstream-of-any-amp reading - this
    // meter (Juma-sourced) is unchanged, just no longer mislabeled as the
    // only possible SWR source.
    [[nodiscard]] MeterWidget* SwrMeter() const { return _swrMeter; }
    // Fwd Power (Amp), 2026-09-12 (user request: "link the amplifier
    // forward power to it[s own] live meter in the tx meters") - reads
    // MainWindow::_amplifier->Current().ForwardPowerWatts, the SAME
    // Juma-bridge source AmplifierWindow's own _amplifierPowerBar already
    // shows (0-200W real hardware range, not this window's other Fwd
    // Power meter's 0-10W HL2-onboard-sensor range - genuinely different
    // physical measurement point, downstream of the HL2 at the amp
    // itself). Reads 0.0 when no amp is connected, same idle convention
    // as SwrMeter() just above (same data source, same "no measurement"
    // case).
    [[nodiscard]] MeterWidget* AmpForwardPowerMeter() const { return _ampForwardPowerMeter; }
    // SWR (HL2), 2026-08-31 - the HL2 board's OWN onboard forward/reflected
    // bridge (MainWindow::_forwardPowerPeakRaw/_reflectedPowerPeakRaw via
    // Hl2NativeSwrCalculator::ComputeFromRawAdc), measuring the match at the
    // HL2's own RF output - upstream of any amp/tuner in the chain, a
    // genuinely different physical point from SwrMeter() above (Juma, at
    // the amp) and the ATR-1000 tuner's own panel (further downstream,
    // near the antenna - see atr1000_window.hpp). Reads 1.0 (perfect match)
    // at idle/no-TX by convention, matching MeterWidget's own idle-state
    // handling elsewhere in this window - unlike SwrMeter()'s deliberate
    // 0.0 "no measurement" convention, since this reading has no external-
    // hardware-not-connected case to distinguish (the sensor is always
    // present on this board), only "no RF present right now."
    [[nodiscard]] MeterWidget* Hl2NativeSwrMeter() const { return _hl2NativeSwrMeter; }

    // TX spectrum, 2026-08-16 (user: "No TX spectrum analyzer exists in
    // this app at all — address that"). Reuses the exact same
    // hl2::wdsp::SpectrumAnalyzer/SpectrumWidget classes RX1/RX2 already
    // use (see MainWindow::_txSpectrumAnalyzer's own header remarks for
    // the real WDSP tap point and sample-rate reasoning) - this window
    // just owns the display widget, MainWindow drives it the same way it
    // already drives every meter above.
    [[nodiscard]] SpectrumWidget* TxSpectrum() const { return _txSpectrumWidget; }
    /// A HUD takes the TX spectrum (the spectrum, Display Grid and width text, all of it) into its own window and hands it back with ReturnSpectrumHost; while it
    /// is away neither the row here nor the floating panel shows. Null when another HUD already has it.
    [[nodiscard]] QWidget* BorrowSpectrumHost(QWidget* newParent);
    void ReturnSpectrumHost();

    // The radio's forward power, SWR (HL2) and the amp's forward power are part of this window, or in one of their own while that is
    // open. Shows their own window, raises it and remembers that it was open.
    void ShowPowerSwrWindow();
    /// Shows or hides the amplifier's forward power and SWR meters to match the amplifier option.
    void ApplyAmplifierOption();
    [[nodiscard]] QMainWindow* PowerSwrWindow() const { return _powerSwrWindow; }
    /// The TX bandwidth as text, shown on the Display Grid line under the spectrum.
    void SetTxWidthText(const QString& text);
    /// Told every meter tick whether the radio is transmitting (drives "show the TX spectrum only while transmitting").
    void SetTxActive(bool transmitting);

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void FitSpectrumShape();
    void hideEvent(QHideEvent* event) override;

private:
    void BuildUi();

    void BringSpectrumPanelToFront();
    void AddMicToneMenu(QMenu& menu);   // right-click: Bass / Middle / Treble of the microphone, 1 dB a click
    void ApplyMeterLook();   // the separate meters, or the board in the chosen layout
    TxBoard* _board = nullptr;

public:
    /// Moves the TX spectrum (and its Display Grid tick) between this window and its own floating panel. The two options that
    /// drive this window's spectrum ("in its own window", "Show only on TX") live in Settings > Display; MainWindow calls these.
    void SetSpectrumFloating(bool floating);
    /// Shows or hides the TX spectrum (panel or row) according to "Show only on TX" and the current PTT state.
    void UpdateSpectrumVisibility();

private:

    void PlacePowerMeters(bool ownWindow);   // into their own window, or back into this one
    void RefitHeight();                      // after meters came or went
    QWidget* _powerSlot = nullptr;           // their row here
    QWidget* _powerHost = nullptr;           // the three meters; lives in _powerSlot or the own window
    MainWindow* _mainWindow; // not owned
    QMainWindow* _powerSwrWindow = nullptr; // child of the main window, hidden not closed

    MeterWidget* _micMeter = nullptr;
    MeterWidget* _alcMeter = nullptr;
    MeterWidget* _alcCompressionMeter = nullptr;
    MeterWidget* _cfcCompressionMeter = nullptr;
    MeterWidget* _cfcAverageMeter = nullptr;
    MeterWidget* _compressionMeter = nullptr;
    MeterWidget* _eqMeter = nullptr;
    MeterWidget* _levelerMeter = nullptr;
    MeterWidget* _levelerGainMeter = nullptr;
    MeterWidget* _forwardPowerMeter = nullptr;
    QWidget* _psBadge = nullptr;   // PureSignalBadge (defined in the .cpp)
    MeterWidget* _swrMeter = nullptr;
    MeterWidget* _ampForwardPowerMeter = nullptr;
    MeterWidget* _hl2NativeSwrMeter = nullptr;
    SpectrumWidget* _txSpectrumWidget = nullptr;
    // Optional separate TX spectrum panel (user, 2026-10-16). _spectrumHost (spectrum + Display Grid) lives in _spectrumSlot
    // inside this window, or in _spectrumPanel (its own top-level window) while "TX spectrum in its own window" is ticked.
    QLabel* _txWidthLabel = nullptr;
    AutoFitText* _txWidthFit = nullptr; // shrinks the width text's font to fit the room (owned by the label)
    bool _txActive = false;
    bool _spectrumFloated = false; // where the spectrum host is now: in its own panel (true) or in this window's row
    QWidget* _customDock = nullptr;
    bool _spectrumBorrowed = false;   // a HUD has the spectrum host (see BorrowSpectrumHost)
    QWidget* _spectrumHost = nullptr;
    QWidget* _spectrumSlot = nullptr;
    QWidget* _spectrumPanel = nullptr;
};

} // namespace hl2::gui
