#pragma once

#include <QDockWidget>
#include <QList>
#include <QPointer>
#include <QString>
#include <QWidget>

class QCloseEvent;
class QMenu;
class QCheckBox;
class QHBoxLayout;
class QShowEvent;
class QButtonGroup;

// Rx2Window (2026-08-31, converted to a real QDockWidget 2026-09-01) - RX2's
// own receiver controls + spectrum/waterfall, converted from embedded
// MainWindow central-layout content (leftColumn/rightColumn) into a real
// independent top-level window - see Rx1Window's own header remarks for the
// full "why" (same feature, this is RX2's half), including the 2026-09-01
// QDockWidget conversion ("can the rx windows be snapped back into the
// original main window as an option") and how MainWindow::saveState()/
// restoreState() now persists docked-vs-floating state instead of this
// class's old self-contained geometry save/restore. Holds two already-
// fully-built widget subtrees, unchanged: MainWindow::_receiverPanel2
// (ReceiverPanel::BuildUiRx2) and MainWindow::_spectrumGroup2 (built inline
// in MainWindow::BuildUi) - this class only decides where those two
// top-level pointers get laid out.
//
// Unlike Rx1Window, this one keeps DockWidgetClosable in setFeatures() (see
// BuildUi) - same hide-not-destroy closeEvent, same persisted
// "rx2Window/shown" flag every other window here uses (see ControlsWindow's
// own header remarks for the fullest write-up of that convention) - RX2 is
// a real receiver but an opt-in second one, gated by
// MainWindow::_rx2EnabledCheck via MainWindow::OnRx2EnabledToggled (which
// shows/hides this window directly, replacing the old "hide the embedded
// widgets so RX1 reclaims the space" mechanism the shared leftColumn/
// rightColumn layout used to need) - show()/hide() work identically on a
// QDockWidget whether it's currently docked or floating, so that mechanism
// needed no change for this conversion.
namespace hl2::gui {

class MainWindow;

class Rx2Window : public QDockWidget {
    Q_OBJECT

public:
    explicit Rx2Window(MainWindow* mainWindow, QWidget* parent = nullptr);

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

    Rx2Window(const Rx2Window&) = delete;
    Rx2Window& operator=(const Rx2Window&) = delete;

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
