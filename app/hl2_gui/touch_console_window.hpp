#pragma once

#include <array>
#include <vector>

#include <QRect>
#include <QString>

#include <QMainWindow>

#include "hl2/wdsp/wdsp_channel.hpp"
#include "touch_console_layout.hpp"

class QGridLayout;
class QMenu;
class QLayout;
class QLabel;
class QPushButton;
class QSlider;
class QTimer;
class QVBoxLayout;
class QCloseEvent;
class QEvent;
class QHideEvent;
class QKeyEvent;
class QResizeEvent;
class QShowEvent;
class QWheelEvent;

// Touch-optimized second window, 2026-08-03 - user: wants touch
// controls for the radio + Antenna Switch + Juma amplifier usable on a
// 10-point multitouch monitor while the main window sits on another
// display. Deliberately NOT a shrunk copy of MainWindow - no nav rail,
// no TX EQ/CFC/spectrum/precision controls, just the essentials a
// finger can hit reliably.
//
// Reworked 2026-09-26 into a kiosk-style console (user: "bigger buttons suitable for touchscreen controls like a
// kiosk"): finger-sized tiles for the frequency (tap it for a number pad), bands, modes, favourites, tuning step,
// RIT/split, volume, noise reduction/blanker/notch/AGC/squelch, antenna switch, amplifier and PTT. It has two
// layouts and switches between them on its own: landscape for a 2560x1440 screen and portrait (one column) for a
// 1080x1920 screen. A "Full screen" tile hides the title bar for kiosk use.
//
// PTT here is hold-to-talk: the radio transmits only while the finger is on the tile, and stops when it lifts
// (or the window is hidden or loses focus). The "Latch TX" tile is the explicit opt-in for tap-to-hold; a latched
// transmission ends by tapping PTT again or automatically after three minutes.
//
// Owns NONE of the actual radio/hardware state - reads/drives
// everything through MainWindow's own narrow public "touch" API (see
// MainWindow.hpp's own remarks) so there is exactly one RadioSession/
// RxChannel/TxChannel/AntennaSwitchController/JumaController in the
// whole process no matter how many windows are open. Refreshes via a
// plain poll timer (200ms) for radio state (no change-signal exists on
// MainWindow for that yet - polling matches this project's own
// established _meterTimer pattern), but connects DIRECTLY to
// AntennaSwitchController/JumaController's own real signals for their
// state (those already exist and fire on the GUI thread - no need to
// duplicate polling for data that's already pushed).
namespace hl2::gui {

class MainWindow;
class MeterWidget;
class TuningDialWindow;
class SpectrumWidget;
class WaterfallWidget;
class TcLayoutOverlay; // the drag/resize edit-mode surface - defined in touch_console_window.cpp, see its own remarks

// Custom layout (2026-10-01, user: "the full drag-and-drop editor"): the panels, their cells and the drop rules are in
// touch_console_layout.hpp. A layout is saved per screen resolution, orientation and look, so moving the console between
// screens keeps each its own arrangement.
class TouchConsoleWindow : public QMainWindow {
    Q_OBJECT

public:
    /// Rebuilds the console's own style sheet after an accent or panel-gradient change.
    void ReapplyTheme() { ApplyScale(); }
    /// RX1's spectrum, passed on by the main window for the spectrum panel.
    void FeedSpectrum(const std::vector<float>& pixels, float minDb, float maxDb, const WaterfallWidget* rx1);
    void FeedSpectrumRange(double minHz, double maxHz, double tunedHz);
    /// Hides the antenna switch and amplifier rows for hardware the operator does not have (Settings > External Devices).
    void ApplyOptionalHardware();

    explicit TouchConsoleWindow(MainWindow* mainWindow, QWidget* parent = nullptr);
    ~TouchConsoleWindow() override;

    TouchConsoleWindow(const TouchConsoleWindow&) = delete;
    TouchConsoleWindow& operator=(const TouchConsoleWindow&) = delete;

    // Read-only for TcLayoutOverlay's own paintEvent/hit-testing; the only
    // way to change a cell is CommitPanelCell, which also persists and
    // rebuilds the grid - there is no "set without saving" path, so the
    // overlay's own in-progress drag is tracked in ITS OWN member, not here.
    [[nodiscard]] TcLayoutCell PanelCell(TcPanel panel) const { return _currentLayout[static_cast<int>(panel)]; }
    void CommitPanelCell(TcPanel panel, TcLayoutCell cell, bool resizing);
    void ResetCurrentLayout(); // back to the built-in default for this orientation
    [[nodiscard]] bool PanelUsed(TcPanel panel) const { return TcPanelUsed(panel, _modern) && (panel != TcPanel::Dial || _hasDial); }
    [[nodiscard]] bool IsModern() const { return _modern; }
    // Panels the user has removed from this resolution/orientation's layout (edit mode > panel chips). Signal can't be removed: it holds the
    // Edit Layout button, the only way back into edit mode.
    [[nodiscard]] bool PanelHidden(TcPanel panel) const {
        if (_receiverOnly && (panel == TcPanel::Ptt || panel == TcPanel::Tx || panel == TcPanel::Amp)) return true;   // nothing to transmit with
        return (_hiddenPanels >> static_cast<int>(panel)) & 1u;
    }
    void SetPanelHidden(TcPanel panel, bool hidden);
    [[nodiscard]] int GridRows() const { return _portrait ? kTcPortraitRows : kTcLandscapeRows; }
    [[nodiscard]] bool IsEditingLayout() const { return _editingLayout; }
    [[nodiscard]] QString ActiveLayoutLabel() const; // "3840x2160 landscape" etc, for the overlay/button to show
    // The Edit Layout/Reset Layout tiles live INSIDE the Signal panel, which
    // the edit-mode overlay also covers (so a drag can start anywhere) -
    // without this, there would be no way to ever leave edit mode again,
    // since the overlay swallows the very click meant for its own exit
    // button. TcLayoutOverlay checks these first, before any hit-test, and
    // calls ToggleEditLayout()/ResetCurrentLayout() directly rather than
    // trying to forward the raw event to the real (fully obscured) button.
    [[nodiscard]] QRect EditButtonRect() const;
    [[nodiscard]] QRect ResetButtonRect() const;
    void ToggleEditLayout();

protected:
    /// Mouse wheel tuning, 2026-08-08 - user: "the touch screen and main
    /// window should both use the mouse wheel for tunning". Window-wide
    /// override (not scoped to the frequency tile specifically) so it works
    /// no matter where over the console the cursor is; QSlider children
    /// still consume their own wheel events first when hovered directly.
    void wheelEvent(QWheelEvent* event) override;
    /// Save screen layout, 2026-08-14 - persists geometry and (see MainWindow::RestoreWindowLayout) a "shown" flag.
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    /// Never leave the radio transmitting because the console vanished.
    void hideEvent(QHideEvent* event) override;
    /// Losing focus (another window opened over the kiosk) ends a held, unlatched transmission.
    void changeEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override; // Esc leaves full screen

private slots:
    void OnRefreshTimerTick();
    void OnAntennaSwitchUpdated();
    void OnAntennaSwitchConnectionChanged(bool connected);
    void OnAmplifierUpdated();
    void OnAmplifierConnectionChanged(bool connected);

private:
    void BuildUi();
    void RebuildAntennaTiles();
    void RefreshFavoriteTiles();
    void ApplyLayout(bool portrait);    // sets _portrait, (re)loads the right saved/default layout, places all 9 panels from it
    void ApplyLayoutFromCells();        // places all 9 panels per _currentLayout - the one placement function both orientations share
    QString ResolutionKey() const;      // e.g. "3840x2160" from the screen this window is currently on
    void LoadCustomLayout();  // QSettings[ResolutionKey()/orientation] -> _currentLayout, or the built-in default if unset/unparsable
    void SaveCustomLayout();  // _currentLayout -> QSettings[ResolutionKey()/orientation]
    void SyncEditOverlay();   // positions/shows/hides _layoutOverlay and refreshes its button's label
    QWidget* PanelWidget(TcPanel panel) const; // the 9 _xxxPanel members, indexed - used by ApplyLayoutFromCells
    void ApplyScale();                  // (re)builds the style sheet at the current size
    void ApplyLook();                   // moves the shared pieces to where the chosen look keeps them
    void SetModernLook(bool modern);
    void ShowConsoleMenu();             // Modern look: full screen, display mode, layout and look
    [[nodiscard]] unsigned ShownPanels() const;
    void UpdateAmplifierMeters();
    void ReflowBandTiles();             // wraps the band tiles to the band panel's width
    void SetFullScreen(bool on);
    void EditFrequency(int receiver);   // opens the number pad (0 = RX1, 1 = RX2)
    // touch_console_extra.cpp: the RX2, transmit and spectrum panels, ready-made layouts and the choice of buttons.
    void BuildExtraPanels(QWidget* central);
    void UpdateExtraPanels();
    void EndConsoleTransmitExtras();    // stops TUNE or a voice keyer clip that this window started
    void RebuildKeyerTiles(int clips);
    void ApplyButtonChoice();           // shows the chosen bands, modes and receiver buttons
    void ChooseButtons();
    void AddLayoutMenu(QMenu& menu);
    void UseLayout(const TcCells& cells, unsigned hidden);
    void PttPressed();
    void PttReleased();
    void SetTransmit(bool on);          // keys/unkeys through MainWindow, only ever changing state we asked for
    void EndLatchedTransmit();
    void ReleaseTransmitIfHeld();       // hide/focus loss/destruction: unkey what this window keyed

    MainWindow* _mainWindow; // not owned

    bool _portrait = false;
    bool _hasDial = true;               // false when the Loupedeck option was not installed (as View > Tuning Dial)
    bool _modern = false;               // QSettings touchConsole/look: 0 Classic, 1 Modern
    int _lookTick = 0;
    int _fittedHardware = -1;           // which optional devices the layout was last arranged for
    bool _layoutBuilt = false;
    QGridLayout* _rootGrid = nullptr;

    // Custom layout state - see TcLayoutCell's own remarks above.
    TcCells _currentLayout{};
    unsigned _hiddenPanels = 0; // bit per TcPanel, saved with the layout
    QString _activeResolutionKey; // ResolutionKey() as of the last LoadCustomLayout() call
    bool _editingLayout = false;
    TcLayoutOverlay* _layoutOverlay = nullptr; // the drag/resize surface, raised over `central` only while editing
    QPushButton* _editLayoutButton = nullptr;  // toggles _editingLayout; its own label shows the active resolution/orientation
    QPushButton* _resetLayoutButton = nullptr; // always available, not just while editing - resets THIS orientation/resolution only
    QLabel* _layoutResolutionLabel = nullptr;  // "2560x1440 landscape" etc - kept off the buttons themselves, see BuildUi's own remarks

    // Panels (one per group of tiles) - moved between the two arrangements by ApplyLayout.
    QWidget* _freqPanel = nullptr;
    QWidget* _modePanel = nullptr;
    QWidget* _bandPanel = nullptr;
    QWidget* _favPanel = nullptr;
    QWidget* _tunePanel = nullptr;
    QWidget* _audioPanel = nullptr;
    QWidget* _hwPanel = nullptr;
    QLabel* _antCaption = nullptr;
    QLabel* _ampCaption = nullptr;
    QWidget* _statusPanel = nullptr;
    QWidget* _pttPanel = nullptr;

    QGridLayout* _modeGrid = nullptr;
    QGridLayout* _bandGrid = nullptr;
    int _bandColumns = 0;               // how the band tiles are wrapped now
    QGridLayout* _signalButtonGrid = nullptr;
    QGridLayout* _tuneGrid = nullptr;
    QGridLayout* _audioGrid = nullptr;
    QWidget* _volumeBox = nullptr;
    QLabel* _volumeCaption = nullptr;
    QLayout* _hwBodyLayout = nullptr;          // Classic look: where the antenna and amplifier boxes sit
    QWidget* _antennaBox = nullptr;
    QWidget* _ampBox = nullptr;
    QWidget* _dialPanel = nullptr;
    TuningDialWindow* _dial = nullptr;
    QPushButton* _lookButton = nullptr;        // Classic look only: switches to Modern
    QPushButton* _consoleMenuButton = nullptr; // Modern look only
    QWidget* _togglesBox = nullptr;
    QGridLayout* _togglesGrid = nullptr;

    QPushButton* _frequencyButton = nullptr; // shows the frequency, tap opens the number pad
    QLabel* _bandLabel = nullptr;
    QLabel* _clockLabel = nullptr;     // local (this PC's own configured timezone) time, to the right of the frequency
    QLabel* _clockDateLabel = nullptr; // short date under the clock
    // Signal meter - its own "Signal" panel (briefly combined into the
    // frequency panel on 2026-10-01, moved back out same session), a real
    // MeterWidget (not a plain QProgressBar) so it picks up whichever meter
    // style is chosen in Settings, same as every other meter in the app.
    // Follows RX1's own accent preset specifically (user: "have the accent
    // colours that is set for rx1 used for the console"), polled in
    // OnRefreshTimerTick since there's no change-signal for it.
    MeterWidget* _signalMeter = nullptr;
    // Modern look: the meter sits above the frequency; Classic keeps it in the Signal panel.
    QVBoxLayout* _freqColumn = nullptr;
    QVBoxLayout* _statusColumn = nullptr;
    QLabel* _statusCaption = nullptr;
    QString _lastAccentPreset;
    // USB/LSB/AM/FM/CW/DIG - the touch console's own deliberately
    // reduced mode set; CW maps to RxMode::CwU, DIG to RxMode::DigU
    // (upper-sideband variants, the more commonly used of each pair).
    std::array<QPushButton*, 10> _modeButtons{};

    // RX2, transmit and spectrum panels (Modern look).
    QWidget* _rx2Panel = nullptr;
    QPushButton* _rx2Frequency = nullptr;
    QLabel* _rx2Status = nullptr;
    std::array<QPushButton*, 6> _rx2Modes{};
    std::array<QPushButton*, 2> _rx2Steps{};
    QSlider* _rx2Volume = nullptr;
    QWidget* _txPanel = nullptr;
    bool _receiverOnly = false;   // the PTT, TX and amplifier panels and Split are put away
    QPushButton* _tuneTxButton = nullptr;
    std::array<QPushButton*, 2> _driveSteps{};
    QLabel* _driveLabel = nullptr;
    QLabel* _micLabel = nullptr;
    QWidget* _keyerContainer = nullptr;
    std::vector<QPushButton*> _keyerTiles;
    int _keyerBuilt = -1;
    bool _weTuned = false;              // TUNE was switched on here
    bool _weRanKeyer = false;           // the voice keyer was started here (and may still be repeating)
    QTimer* _tuneLimitTimer = nullptr;
    QWidget* _spectrumPanel = nullptr;
    SpectrumWidget* _spectrum = nullptr;
    SpectrumWidget* _freqScope = nullptr;   // behind the Frequency panel when chosen (touchConsole/frequencySpectrum)
    WaterfallWidget* _waterfall = nullptr;
    std::vector<QPushButton*> _bandButtons; // index-parallel with the band combo

    QWidget* _favoritesContainer = nullptr;
    std::vector<QPushButton*> _favoriteTiles; // index-parallel with MainWindow::VfoFavoritesSlots()
    QString _favoriteSignature; // what the tiles were built from, so they are rebuilt when a favourite is saved or cleared

    QPushButton* _stepDownButton = nullptr;
    QPushButton* _stepUpButton = nullptr;
    QPushButton* _stepSizeButton = nullptr; // shows the tuning step, tap cycles it
    QPushButton* _ritButton = nullptr;
    QPushButton* _splitButton = nullptr;

    QSlider* _volumeSlider = nullptr;
    QPushButton* _nrButton = nullptr;
    QPushButton* _nbButton = nullptr;
    QPushButton* _notchButton = nullptr;
    QPushButton* _agcButton = nullptr;
    QPushButton* _squelchButton = nullptr;

    QPushButton* _fullScreenButton = nullptr;
    QPushButton* _displayModeButton = nullptr; // turns the other monitor into a display-only view (MainWindow::SetDisplayMonitorMode)
    QPushButton* _latchButton = nullptr;
    QPushButton* _pttButton = nullptr;

    QLabel* _antennaDot = nullptr;
    QWidget* _antennaTilesContainer = nullptr;
    std::vector<QPushButton*> _antennaTiles;

    QLabel* _ampDot = nullptr;
    QPushButton* _ampOperateButton = nullptr;
    QLabel* _ampMetersLabel = nullptr;

    QTimer* _refreshTimer = nullptr;
    QTimer* _latchTimer = nullptr;

    // PTT state. _weKeyed is true only while this window is the one that turned the radio's PTT on.
    bool _weKeyed = false;
    bool _latched = false;
    bool _ignoreRelease = false; // the press that ended a latched transmission must not also act on release
    bool _pttFingerDown = false;
};

} // namespace hl2::gui
