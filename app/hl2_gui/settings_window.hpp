#pragma once

#include <functional>
#include <vector>
#include "find_anything.hpp"
#include <span>

#include <functional>

#include <QDialog>
#include <QPointer>
#include <QString>

#include "radio_constants.hpp"
#include "settings_links.hpp"

class QCheckBox;
class QCloseEvent;
class QFormLayout;
class QLabel;
class QPushButton;
class QLineEdit;
class QVBoxLayout;
class QWidget;
class QGroupBox;
class QTableWidget;
class QTabWidget;

// GUI-parity Phase 2 (2026-08-13) - the SettingsWindow: every
// TX/RX-tuning surface that isn't either the
// always-visible ReceiverPanel or one of the other new floating windows.
// Tabs: TX (Mode/Width/Show TX Filter/Mic Gain/FM Mic Gain/TX Monitor/
// Leveler/Compressor/Phase Rotator/CTCSS/AM Carrier), TX Graphic EQ, TX CFC
// (scalar controls only - the node table itself lives in the separate
// CfcConfigWindow popup),
// TX DEXP (CPP23-only, see this session's own plan for why
// it lives here), RX Graphic EQ, RX (Auto Attenuate/Step Attenuate live
// HERE,
// not in the always-visible receiver panel), Antenna Switch/Amplifier/TCI
// Server/Audio/VAC/VAC2 setup tabs (unchanged from today's Settings dock).
// CPP23 keeps its own independent TX Mode/Width combo here rather than
// deriving TX mode from RX mode - see this session's own plan for why that
// one control is deliberately NOT mirrored from RX mode.
//
// A QDialog shown via show(), not exec() (avoids a nested Qt event loop
// competing with MainWindow's own 100ms meter timer while this dialog is
// open) rather than the old hidden-by-default QDockWidget "drawer". NOT
// modal, 2026-08-28 - it WAS Qt::ApplicationModal (setModal(true))
// originally, but that blocked user input to every other top-level
// window in the app while open (including MainWindow itself, which on
// Windows meant MainWindow got Win32-disabled and its own close button
// silently stopped working - a real, confirmed "app won't close" bug,
// not just a modality UX annoyance) - see settings_window.cpp's own
// BuildUi remarks. Constructed EAGERLY by MainWindow (not lazily) -
// see MainWindow's own BuildUi remarks: MainWindow::ConnectWorker reads
// this window's widgets (Mic Gain, CFC/DEXP/EQ tables, TX Mode, ...)
// directly and unconditionally the first time the user clicks Connect,
// which could happen before Settings has ever been opened if it were
// lazily constructed like every other new window - the same reasoning
// applies to VfoFavoritesWindow (see its own header remarks).
namespace hl2::gui {

class MainWindow;
class OcLedStripWidget;

class SettingsWindow : public QDialog {
    Q_OBJECT

public:
    /// First-run wizard (2026-10-13): the same switches as the Display tab, without the confirmation boxes.
    /// Low power mode = CPU spectrum, no 3D, 20 fps (see the tick box on the Display tab); false puts the previous settings back.
    void SetLowPowerMode(bool on) { if (_setLowPowerMode) _setLowPowerMode(on); }
    /// Switches the GPU-accelerated (OpenGL) spectrum on or off for RX1 and RX2 by ticking the same boxes as the Display tab.
    void SetGpuSpectrum(bool on);
    void ShowRxEqFloating();
    void ShowTxEqFloating();
    void ShowVoiceKeyerFloating(); // View > Voice Keyer
    /// Opens the tabs a right-click settings link names and brings its section into view.
    /// Every page, section and short-named setting in these tabs, for the find box (Ctrl+K). `show` is given the widget
    /// to bring into view.
    std::vector<FindEntry> FindEntries(const std::function<void(QWidget*)>& show);
    /// Opens the tabs and folded sections holding `target`, scrolls to it and flashes it.
    void RevealWidget(QWidget* target);
    void ShowLink(const SettingsLink& link);
    void ReapplyFloatTheme(); // accent / gradient changed: restyle the TX Bandwidth window
    /// The floating windows that can open at launch (Settings > Display > Windows and Startup).
    enum class FloatPanel { RxEq, TxEq };
    void ShowFloating(FloatPanel panel);
    void CloseFloating(FloatPanel panel);   // closing puts an equaliser back in the Settings page
    bool IsFloatingShown(FloatPanel panel) const;
    /// Told every meter tick whether the radio is transmitting: drives "Show only on TX" for the floating TX equaliser.
    void SetTxActive(bool transmitting);
    explicit SettingsWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    QPointer<QDialog> _midiSetupWindow;   // Settings > External Devices > MIDI setup...
    std::function<void(bool)> _setLowPowerMode;   // set by the Display tab's Low power mode block
    void BuildUi();
    // Settings search (2026-10-05) - see BuildSearchBar's .cpp remarks.
    void BuildSearchBar(QVBoxLayout* root, QTabWidget* tabs);
    void RunSearch(int direction);
    void BuildTxTab(QTabWidget* tabs);
    void BuildFmTab(QTabWidget* tabs);
    void BuildTxProcessingTab(QTabWidget* tabs);
    // Native TX "finishing chain", 2026-08-29 - see tx_finishing_chain.hpp's own
    // remarks. One parent group with a nested QTabWidget (Gate/Parametric
    // EQ/De-esser/Auto-Leveler/Multiband Comp/Reverb) rather than 6 more
    // top-level tabs. Folded into the TX Processing tab, 2026-09-11 -
    // returns the built group instead of adding its own top-level tab.
    // See BuildTxProcessingTab's own .cpp remarks.
    QGroupBox* BuildTxFinishTab(QWidget* parent);
    void BuildPureSignalTab(QTabWidget* tabs);
    void BuildGuiTab(QTabWidget* tabs);
    void BuildRxEqPage(QTabWidget* tabs);   // one tab holding both receivers' Graphic EQs
    QWidget* BuildRxEqPanel();
    QWidget* BuildRxEqPanel2();
    QPushButton* _rxEqFloatButton = nullptr;
    QPushButton* _txEqFloatButton = nullptr;
    QPushButton* _voiceKeyerFloatButton = nullptr;
    QCheckBox* _txEqShowOnTxCheck = nullptr; // floating TX equaliser: only while transmitting, in front
    QCheckBox* _rxEqShowOnRxCheck = nullptr; // floating RX equaliser: only while receiving, in front
    QCheckBox* _ampShowOnTxCheck = nullptr;    // amplifier panel: in front while transmitting, hidden afterwards
    QCheckBox* _ampShowPanelCheck = nullptr;   // External Devices > Show Amplifier panel (the panel only follows TX while this is ticked)
    void UpdateAmpFloatVisibility();
    bool _txActive = false;
    void UpdateTxEqFloatVisibility();
    void UpdateRxEqFloatVisibility();
    void BuildRxTab(QTabWidget* tabs);
    void ShowNoiseControlsAsDials(QFormLayout* form, bool rx2);
    void ShowRemainingControlsAsDials();
    void ShowReceiverControlsAsDials(QFormLayout* agc, QFormLayout* fm, QFormLayout* audio, bool rx2);
    // NNR (WDSP 2.10 neural noise reduction) model/position/tuning rows for one receiver's noise section - shared by
    // the RX1 (Settings > Receive > RX) and RX2 tabs, `rx2` picks which set of MainWindow widgets/keys/handler it drives.
    void AddVoiceNoiseRow(QWidget* parent, QFormLayout* form, bool rx2);   // NR3 and DFN tick boxes
    void AddNnrRows(QWidget* parent, QFormLayout* form, bool rx2);
    void AddExpertDspRows(QWidget* parent, QFormLayout* form, bool rx2);
    void BuildExternalDevicesTab(QTabWidget* tabs);
    // Folded into the HL2 Options tab, 2026-09-11 - returns the built
    // group instead of adding its own top-level tab. See BuildHl2OptionsTab's
    // own .cpp remarks for why.
    QGroupBox* BuildPaSettingsTab(QWidget* parent);
    void BuildDspTab(QTabWidget* tabs);
    void BuildTciTab(QTabWidget* tabs);
    void BuildAudioTab(QTabWidget* tabs);
    QGroupBox* BuildCatSection(QWidget* parent); // CAT control, added to the External Devices tab
    QGroupBox* BuildWsjtxLinkSection(QWidget* parent);
    // Folded into the Audio tab, 2026-09-11 - returns the built group
    // instead of adding its own top-level tab. See BuildAudioTab's own
    // .cpp remarks.
    QGroupBox* BuildVirtualAudioCablesGroup(QWidget* parent);
    // Outer tab housing FreeDV/FT8/FT4/WSPR as its own inner sub-tabs - see
    // this function's own .cpp remarks.
    void BuildDigitalServicesTab(QTabWidget* tabs);
    void BuildFt8Tab(QTabWidget* tabs);
    void BuildFt4Tab(QTabWidget* tabs);
    void BuildJtTab(QTabWidget* tabs);   // JT9 and JT65 receive
    // Band hopping controls shared by the FT8 and FT4 tabs (which = 0 FT8, 1 FT4); see MainWindow::DigitalHopTick.
    void AddDigitalHopControls(QFormLayout* form, QWidget* parent, int which);
    void BuildWsprTab(QTabWidget* tabs);
    void BuildJttyTab(QTabWidget* tabs);
    void BuildCwTab(QTabWidget* tabs);
    void BuildTextModesTab(QTabWidget* tabs);
    void BuildSstvTab(QTabWidget* tabs);
    QWidget* BuildTextRxChoice(QWidget* parent, int slot);
    // Voice Keyer (2026-10-02) - record/play a handful of short voice
    // clips through the real TX chain - see MainWindow's own
    // _voiceKeyerSlots/OnVoiceKeyerPlayClicked remarks for the mechanism.
    void BuildVoiceKeyerTab(QTabWidget* tabs);
    void BuildHl2OptionsTab(QTabWidget* tabs);
    // Folded into the HL2 Options tab, 2026-09-11 - returns the built
    // group instead of adding its own top-level tab. See BuildHl2OptionsTab's
    // own .cpp remarks.
    QGroupBox* BuildOcControlTab(QWidget* parent);
    // Shared builder for one OC Control group (HF or SWL) - both are
    // structurally identical to real reference (band grid + per-pin PA gate
    // + per-pin TX action), differing only in band count/table - see
    // BuildOcControlTab's own .cpp remarks.
    OcLedStripWidget* BuildOcGroupTab(
        QTabWidget* ocTabs, const QString& tabTitle, std::span<const Band> bands, std::span<uint8_t> rxMasks,
        std::span<uint8_t> txMasks, std::span<bool> paGateRx, std::span<bool> paGateTx, std::span<int> txActions,
        const QString& settingsPrefix, QWidget* extraWidget = nullptr);
    // Extracted from BuildOcGroupTab so the Split-Pins VFO-B grid (HF
    // only) can reuse the exact same band/RX/TX checkbox grid without
    // duplicating it - see BuildOcGroupTab's own .cpp remarks.
    QWidget* BuildOcBandGrid(
        QWidget* parent, std::span<const Band> bands, std::span<uint8_t> rxMasks, std::span<uint8_t> txMasks,
        const QString& settingsPrefix);

    MainWindow* _mainWindow; // not owned
    QTabWidget* _rootTabs = nullptr;
    QLineEdit* _searchEdit = nullptr;
    QLabel* _searchStatus = nullptr;
    int _searchIndex = -1;
};

} // namespace hl2::gui
