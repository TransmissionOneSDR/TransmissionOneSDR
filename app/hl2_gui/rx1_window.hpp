#pragma once

#include <QDockWidget>
#include <QList>
#include <QPointer>
#include <QString>
#include <QWidget>

class QCloseEvent;
class QMenu;
class QShowEvent;
class QCheckBox;
class QHBoxLayout;
class QButtonGroup;

// Rx1Window (2026-08-31, converted to a real QDockWidget 2026-09-01) - RX1's
// own receiver controls + spectrum/waterfall, converted from embedded
// MainWindow central-layout content (leftColumn/rightColumn) into a real
// independent top-level window (user: "so rx1 and rx2 ... can be dragged
// onto different monitors independently" - this app is headed toward
// routine 2-3 monitor use). Holds two already-fully-built widget subtrees,
// unchanged: MainWindow::_receiverPanel (built by ReceiverPanel::
// BuildUiRx1) and MainWindow::_spectrumGroup (built inline in
// MainWindow::BuildUi, including the Map/Globe waterfall overlay subsystem
// nested inside it) - this class only decides where those two top-level
// pointers get laid out, it does not rebuild or rewire either one.
//
// 2026-09-01 (user: "can the rx windows be snapped back into the original
// main window as an option") - was a plain QMainWindow (a fully independent
// top-level window with no relationship back to MainWindow beyond the
// non-owning pointer) until this change; now a real QDockWidget added to
// MainWindow via QMainWindow::addDockWidget (see MainWindow::BuildUi's own
// call site), which is what gives Qt's native drag-to-dock/undock/snap
// behavior for free - dragging this window's title bar onto MainWindow
// shows Qt's own dock-area indicators and re-embeds it; dragging it back out
// (or its own floating title-bar button) pops it back into an independent
// window. MainWindow::saveState()/restoreState() (see its own constructor/
// destructor remarks) now captures and restores whichever state - docked or
// floating, and where - this was last left in, replacing this class's old
// self-contained per-window geometry save/restore. Deliberate omission from
// setFeatures(): DockWidgetClosable - RX1 is the primary receiver, not an
// opt-in panel, so (unlike Rx2Window) it gets no close button on its title
// bar at all, matching the pre-existing "always shown" invariant (see this
// class's own closeEvent and MainWindow::ShowRx1Window's own remarks for why
// there's still no persisted "rx1Window/shown" flag anywhere).
//
// Same friend-class/non-owning-MainWindow*-pointer pattern as every other
// floating window in this app (see SettingsWindow's own header remarks for
// the fullest write-up of the convention).
//
// Quick Controls group (2026-09-08, user: "can we move all the settings in
// the nn-sdr controls into nn-sdr rx1") - the former ControlsWindow (a
// separate floating window, now removed) folded into RX1's own body,
// stacked under the receiver panel inside the same scrollable/collapsible
// column. Emptied out and REMOVED entirely 2026-09-13, one request at a
// time: TUNE/2-Tone/TX Power/Mic Gain/RX Volume moved to MainWindow's own
// top bar, Leveler Top removed outright (untouched master still lives in
// SettingsWindow), Compressor Gain/Step Atten moved into ReceiverPanel's
// own "Receive (RX1)" form instead - see MainWindow::BuildUi and
// ReceiverPanel::BuildUiRx1's own remarks at each widget's new home. RX
// Filter Width was dropped rather than moved back in 2026-09-08 - it's
// already visible in ReceiverPanel directly above, a second copy in the
// exact same dock would be redundant.
namespace hl2::gui {

class MainWindow;

// Live dock / float of the RX1 and RX2 windows (user choice 2026-11-11, "risk it"): the title-bar button toggles floating while the
// program runs. On by default; Settings > Display can switch it off again because on some NVIDIA drivers Qt's reparenting of the GPU
// spectrum crashed the program (the reason the button used to be disabled).
[[nodiscard]] bool RxLiveDockAllowed();

class Rx1Window : public QDockWidget {
    Q_OBJECT

public:
    explicit Rx1Window(MainWindow* mainWindow, QWidget* parent = nullptr);

    /// Display-monitor mode: only the frequency, S-meter and spectrum/waterfall stay visible (see MainWindow::SetDisplayMonitorMode).
    void SetDisplayOnly(bool on);
    /// Puts the frequency readout over the top-middle of the spectrum (true) or back in the header row (false).
    void ApplyFrequencyReadoutPlacement(bool onSpectrum);
    /// Puts the band / mode buttons and the AGC ... Squelch row, as one group, onto the spectrum (true) or above it (false).
    void ApplyControlsPlacement(bool onSpectrum);
    [[nodiscard]] bool IsDisplayOnly() const { return _displayOnly; }
    /// Hides this receiver's own band buttons and/or mode buttons while a HUD shows the same buttons (the space goes back to the layout).
    void SetQuickButtonsHidden(bool bands, bool modes);
    /// Docks this receiver into the main window or floats it again (the title bar button and the right-click menu).
    void ToggleFloating();
    /// The right-click choices that act on the whole window (also put at the end of this receiver's spectrum menu).
    void AddWindowMenuItems(QMenu& menu);

    Rx1Window(const Rx1Window&) = delete;
    Rx1Window& operator=(const Rx1Window&) = delete;

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void BuildUi();
    void SyncModeButtonsFromCombo();
    void SyncBandButtonsFromCombo();

    MainWindow* _mainWindow; // not owned
    QHBoxLayout* _centerGroupLayout = nullptr; // header: [frequency readout][signal meter]

    // Display-monitor mode (2026-09-26): hides every button/control here and leaves the frequency, S-meter and the spectrum +
    // waterfall. Only widgets that were visible are hidden (and shown again), so nothing that was hidden on purpose reappears.
    void ApplyQuickButtonHiding();
    bool _hideBands = false;
    bool _hideModes = false;
    QWidget* _bandRow = nullptr;
    QWidget* _modeRow = nullptr;
    QWidget* _controlsRow = nullptr;
    void UpdateHeaderRowVisibility();
    QCheckBox* _rowsOnSpectrumCheck = nullptr;   // hidden: where the button group is
    bool _readoutOnSpectrum = false;
    QList<QWidget*> _displayHideWidgets;
    QList<QPointer<QWidget>> _hiddenByDisplayMode;
    QString _spectrumGroupTitle;
    bool _displayOnly = false;

    QButtonGroup* _modeButtonGroup = nullptr;
    QButtonGroup* _bandButtonGroup = nullptr;
};

} // namespace hl2::gui
