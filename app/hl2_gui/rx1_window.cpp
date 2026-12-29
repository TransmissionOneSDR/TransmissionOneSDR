#include "rx1_window.hpp"
#include "radio_link.hpp"
#include "rx_offset_buttons.hpp"
#include "spectrum_rows_overlay.hpp"
#include "settings_window.hpp"
#include "window_options_menu.hpp"
#include "hud_options_menu.hpp"

#include <array>

#include <QAbstractButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSizePolicy>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>
#include <QWidgetAction>

#include <QGroupBox>

#include "main_window.hpp"
#include "meter_widget.hpp"
#include "receiver_panel.hpp"
#include "theme.hpp"
#include <QStackedWidget>
#include "vfo_display.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

#include <QMessageBox>
#include <QSettings>

namespace hl2::gui {

namespace {
constexpr int kFreeDvButtonId = 100;   // in the mode button group, clear of the mode combo's indices
}

bool RxLiveDockAllowed() { return QSettings().value("gui/rxLiveDock", true).toBool(); }

Rx1Window::Rx1Window(MainWindow* mainWindow, QWidget* parent)
    : QDockWidget(parent), _mainWindow(mainWindow) {
    setObjectName("rx1Dock"); // required for QMainWindow::saveState()/restoreState() to identify this dock widget
    // No DockWidgetClosable - RX1 is the primary receiver, not an opt-in
    // panel (see this class's own header remarks). Docked-vs-floating
    // placement and geometry are decided by MainWindow::BuildUi's own
    // addDockWidget/setFloating call (first run) or MainWindow::
    // restoreState (a previously saved layout, applied once from
    // MainWindow::showEvent) - not by dragging this dock's own title bar.
    //
    // 2026-09-04: DockWidgetMovable/DockWidgetFloatable (which together
    // gave the drag-to-dock/undock behavior) removed entirely - live
    // docking/floating this panel reliably crashes the process on this
    // hardware, a confirmed NVIDIA/Qt driver interaction unrelated to
    // this app's own GL widget usage (see
    // a project note for
    // the full investigation - the SAME QWidget::setParent()-driven
    // reparenting this feature performs live is what the startup-time fix,
    // MainWindow::showEvent, already had to defer for the exact same
    // reason). Whichever docked/floating state was last saved still
    // restores correctly at startup; it just can no longer be changed by
    // dragging while running.
    setFeatures(QDockWidget::NoDockWidgetFeatures);
    setAllowedAreas(Qt::AllDockWidgetAreas);
    BuildUi();

#ifdef _WIN32
    // Stay visible when the main window is minimized, 2026-09-06 (user:
    // "when it is minimised i need the rx windows to stay open and
    // visible"). A floating QDockWidget is still a native Win32 "owned"
    // window of its QMainWindow parent (Qt sets GWLP_HWNDPARENT for any
    // top-level widget constructed with a non-null Qt parent), and
    // Windows automatically minimizes/hides OWNED windows whenever their
    // owner minimizes - that's the actual cause, a documented OS
    // behavior, not a Qt bug. Clearing just the native owner link (NOT
    // the Qt parent itself - QMainWindow's own dock-widget save/restore
    // bookkeeping still needs that intact) breaks the OS-level cascade
    // without touching Qt's own reparenting machinery at all - this never
    // calls setParent() or recreates the native window, so it's unrelated
    // to the confirmed NVIDIA/Qt live-reparenting crash documented just
    // above (that crash is specifically about QWidget::setParent()-driven
    // reparenting; this is a single native window-style call on the
    // already-existing HWND). Re-applied every time floating turns on
    // (topLevelChanged), since re-docking then re-floating recreates the
    // native top-level window - and its owner link - from scratch; also
    // applied once immediately below for the case where this dock
    // restores as already-floating from a saved layout before this
    // connect() would ever see a change. Deferred one event-loop
    // iteration (QTimer::singleShot(0, ...)) rather than applied
    // synchronously inside the signal handler - confirmed by live testing
    // that the synchronous version didn't stick (GetWindowLongPtr read
    // back the owner as still set): Qt likely finishes recreating the
    // real native top-level window for the floating transition AFTER
    // topLevelChanged is emitted, so a synchronous clear here was hitting
    // a transient/stale handle that Qt then replaced anyway. Deferring
    // lets that finish first.
    connect(this, &QDockWidget::topLevelChanged, this, [this](bool floating) {
        if (!floating) return;
        QTimer::singleShot(0, this, [this] { if (isFloating()) SetWindowLongPtr(reinterpret_cast<HWND>(winId()), GWLP_HWNDPARENT, 0); });   // re-checked: a saved layout may have docked it since
    });
    if (isFloating()) {
        QTimer::singleShot(0, this, [this] { if (isFloating()) SetWindowLongPtr(reinterpret_cast<HWND>(winId()), GWLP_HWNDPARENT, 0); });   // re-checked: a saved layout may have docked it since
    }
#endif
}

// Qt restores the Windows owner link whenever the native window is recreated (the one-time clear in the constructor does
// not survive that), so drop it again on every show while floating. Unlike RX2, RX1 is not forced to float: a docked
// layout is a valid saved state for it.
void Rx1Window::showEvent(QShowEvent* event) {
    QDockWidget::showEvent(event);
#ifdef _WIN32
    QTimer::singleShot(0, this, [this] {
        if (isFloating() && isVisible()) SetWindowLongPtr(reinterpret_cast<HWND>(winId()), GWLP_HWNDPARENT, 0);
    });
#endif
}

void Rx1Window::closeEvent(QCloseEvent* event) {
    // RX1 is the primary receiver, not an opt-in panel - unlike every other
    // floating window in this app (which hide-not-destroy on close, see
    // ControlsWindow's own closeEvent remarks), RX1 shouldn't be closable
    // at all. With no DockWidgetClosable feature there's no title-bar close
    // button to click in the first place, but ignoring the event outright
    // here is still a defensive backstop (e.g. Alt+F4 while floating).
    // There's deliberately no "rx1Window/shown" QSettings key anywhere (see
    // MainWindow::ShowRx1Window's own remarks) - this is the other half of
    // that same "always shown" decision.
    event->ignore();
}

void Rx1Window::ToggleFloating() {
    if (!RxLiveDockAllowed()) {
        QMessageBox::information(this, "RX1", "Docking and floating while running is switched off. Tick \"Let RX1 and RX2 dock and float while running\" in Settings > Display to use it.");
        return;
    }
    setAllowedAreas(Qt::AllDockWidgetAreas);   // MainWindow keeps these floating-only while the option is off
    _mainWindow->MoveRxDockSafely(1, [this] { setFloating(!isFloating()); });
}

void Rx1Window::AddWindowMenuItems(QMenu& menu) {
    QAction* dock = menu.addAction(isFloating() ? "Dock RX1 into the main window" : "Float RX1 as its own window");
    // Later: docking moves the very widgets the menu was opened on.
    connect(dock, &QAction::triggered, this, [this] { QTimer::singleShot(0, this, [this] { ToggleFloating(); }); });
}

void Rx1Window::BuildUi() {
    setWindowTitle("Transmission One SDR RX1");
    setProperty("MainGradient", true);   // takes the optional gradient background (theme.hpp MainWindowStyleSheet)
    setStyleSheet(MainWindowStyleSheet());

    // Custom title bar, 2026-09-01 - Qt's default QDockWidget::title
    // subcontrol rendering turned out to be silently suppressed by this
    // app's own fluent stylesheet (see theme.hpp's own remarks at
    // #dockTitleBar) - a real QToolButton instead of a QSS-only subcontrol,
    // so the float toggle is actually visible/clickable. No close button -
    // see this class's own header remarks for why RX1 has none.
    //
    // No text label here (2026-09-01, user: "put the NN-SDR RX1 and rx2
    // labels in the same position as the frequency and signal meters, keep
    // it aligned left") - moved into the body instead, stacked directly
    // above the VFO/Signal row inside the SAME centered headerGroup (see
    // below) so it shares that group's exact left edge and travels with it
    // if the window is resized, rather than sitting at a fixed left margin
    // that only coincidentally lined up before. This strip keeps its own
    // orange accent border (#dockTitleBar's own styling, theme.hpp) and
    // stays a real drag handle either way - the accent bar plus float/
    // close buttons are enough to still read as a title bar with no text.
    auto* titleBar = new QWidget(this);
    titleBar->setObjectName("dockTitleBar");
    auto* titleBarLayout = new QHBoxLayout(titleBar);
    // Margins 10,2,4,2 and a smaller icon, not the original 10,4,4,4 +
    // default icon size, 2026-09-17 (user: "the blank space that runs
    // along the top of each rx 1 and rx 2 windows... can the height of
    // that be reduced") - this bar only ever hosts a single disabled
    // float button, so there's no content reason for it to be this tall.
    // Scoped entirely to this file/Rx2Window's own identical change -
    // theme.hpp's shared dockTitleButton padding was left untouched
    // (user: "i just wanted the title bar to be reduce in height and
    // everything else left alone").
    titleBarLayout->setContentsMargins(10, 2, 4, 2);
    titleBarLayout->addStretch(1);
    auto* floatButton = new QToolButton(titleBar);
    floatButton->setToolTip("Floats this receiver in its own window, or docks it back.");
    floatButton->setObjectName("dockTitleButton");
    floatButton->setIconSize(QSize(12, 12));
    floatButton->setIcon(style()->standardIcon(QStyle::SP_TitleBarNormalButton));
    // Live float/dock toggling DISABLED, 2026-09-07 (user decision, after
    // three separate same-day fix attempts - structural detach, then
    // deferring the restore one event-loop tick, then a second deferred
    // tick - each confirmed via a real WinDbg stack trace to fail on the
    // very next live reproduction, all landing in the exact same place:
    // Qt's own float-transition lifecycle for a QOpenGLWidget genuinely
    // isn't safe to synchronize with externally by guessing at timing).
    // setFloating() triggers Qt's own native
    // qSendWindowChangeToTextureChildrenRecursively reparenting walk,
    // which generates a paint event for this dock's own GPU spectrum
    // renderer (a QOpenGLWidget, inside _spectrumGroup) while its GL
    // context is mid-teardown/recreation from that same reparent -
    // QOpenGLFunctions::glUseProgram dereferencing a stale function table,
    // a genuine Qt/driver-interaction bug (see
    // a project note), not
    // something this app's own rendering code does wrong. This is the
    // SAME underlying bug the 09-04 investigation already had to remove
    // drag-to-float (DockWidgetMovable/DockWidgetFloatable) for - this
    // button was just the one remaining way to trigger the identical
    // crash, and it's no more fixable from here than drag-to-float was.
    // Kept visible but disabled (not removed) so its own presence still
    // documents that this IS a real, deliberate feature, not a bug -
    // whichever docked/floating state was last saved still restores
    // correctly at startup (MainWindow::restoreState); it just can no
    // longer be changed live while running, exactly the same restriction
    // drag-to-float already has.
    // RE-ENABLED 2026-11-11 at the user's request (their choice: live dock/float, accepting the crash risk above). The button toggles
    // floating; Settings > Display > "Let RX1/RX2 dock and float while running" switches it off again (default on).
    floatButton->setAccessibleName("Dock or float this receiver window");
    floatButton->setAutoRaise(true);
    connect(floatButton, &QToolButton::clicked, this, [this] { ToggleFloating(); });
    titleBarLayout->addWidget(floatButton);
    setTitleBarWidget(titleBar);

    auto* central = new QWidget(this);
    auto* outerLayout = new QVBoxLayout(central);
    outerLayout->setContentsMargins(4, 4, 4, 4);
    outerLayout->setSpacing(6);

    // Frequency + S-meter header, moved here 2026-09-01 (user: "both rx1
    // and rx2 need the frequency and signal meter in their own panels"),
    // then switched from stacked to side-by-side later the same day (user:
    // "move the signal display to sit to the right of the frequency
    // display") - previously lived in MainWindow's own top bar (2026-08-29
    // placement, see main_window.cpp's own removed makeTopBarRxGroup
    // remarks) - now that RX1/RX2 are separate floating windows that can
    // sit on different monitors, the top bar isn't necessarily
    // visible/nearby, so each window needs its own readout. _vfoDisplay/
    // _sMeterBar are already fully built by the time this runs
    // (ReceiverPanel::BuildUiRx1 constructs them but doesn't add them to
    // its own form layout - see that file's own remarks) - reparented here
    // the same way _receiverPanel/_spectrumGroup are just below, not
    // rebuilt. Centered horizontally (stretch on both sides, 2026-09-01,
    // user: "move both rx1 and rx2 frequency and signal meters so they are
    // centred horizontally" - was left-aligned with a single trailing
    // stretch before this) rather than stretched full window width - these
    // are compact, fixed-size-ish widgets that looked odd artificially
    // stretched when tried without a stretch on either side.
    //
    // "Transmission One SDR RX1" label, moved here from the title bar same day (see
    // BuildUi's own title-bar remarks for why) - user then corrected this
    // same day from an earlier stacked-above attempt ("needs to be on the
    // same level as the frequency and signal meter") - so it sits IN the
    // same QHBoxLayout as the VFO/Signal row, as the first widget, rather
    // than on its own row above it.
    auto* headerRow = new QWidget(central);
    auto* headerRowLayout = new QHBoxLayout(headerRow);
    headerRowLayout->setContentsMargins(0, 0, 0, 0);
    auto* headerGroup = new QWidget(headerRow);
    auto* headerGroupLayout = new QHBoxLayout(headerGroup);
    headerGroupLayout->setContentsMargins(0, 0, 0, 0);
    headerGroupLayout->setSpacing(12);
    // The "RX1" label sits at the left of the AGC Mode row below, not above it (user, 2026-10-26).

    // Quick band buttons, 2026-09-17 (user: "add the different bands to
    // match the new modes buttons" -> "band button placement to the left of
    // the modes buttons") - same "visual mirror, not a parallel data path"
    // pattern as the mode buttons just below: every click drives
    // _mainWindow->_bandCombo's setCurrentIndex, so OnBandSelected and every
    // persistence/restore path already wired to it (radio_constants.hpp's
    // own kBands) stays the single real source of truth. Indices match
    // kBands/_bandCombo's own construction order exactly
    // (ReceiverPanel::BuildUiRx1). Synced (checked + enabled state) by
    // SyncBandButtonsFromCombo, same currentIndexChanged + clockTimer-tick
    // wiring as the mode buttons.
    auto* bandRow = new QWidget(headerGroup);
    auto* bandRowLayout = new QHBoxLayout(bandRow);
    bandRowLayout->setContentsMargins(0, 0, 0, 0);
    bandRowLayout->setSpacing(3);
    _bandButtonGroup = new QButtonGroup(bandRow);
    static const std::pair<const char*, int> kBandQuickButtons[] = {
        {"160m", 0}, {"80m", 1}, {"60m", 2}, {"40m", 3}, {"30m", 4}, {"20m", 5},
        {"17m", 6}, {"15m", 7}, {"12m", 8}, {"11m", 9}, {"10m", 10},
    };
    for (const auto& [label, comboIndex] : kBandQuickButtons) {
        auto* bandButton = new QPushButton(label, bandRow);
        bandButton->setObjectName("modeQuickButton");
        bandButton->setCheckable(true);
        bandRowLayout->addWidget(bandButton);
        _bandButtonGroup->addButton(bandButton, comboIndex);
        connect(bandButton, &QPushButton::clicked, this,
                [this, comboIndex] { _mainWindow->_bandCombo->setCurrentIndex(comboIndex); });
    }
    // Shortwave broadcast bands (2026-10-29): one "SW" button with a menu of the bands, so the row stays short. It shows checked while a
    // shortwave band is the current one.
    {
        auto* swButton = new QPushButton("SW", bandRow);
        swButton->setObjectName("modeQuickButton");
        swButton->setCheckable(true);
        auto* swMenu = new QMenu(swButton);
        for (int i = static_cast<int>(kBands.size()); i < FirstVhfComboIndex(); ++i) {
            const Band* band = BandForComboIndex(i);
            swMenu->addAction(band->Name, this, [this, i] { _mainWindow->_bandCombo->setCurrentIndex(i); });
        }
        swButton->setMenu(swMenu);
        bandRowLayout->addWidget(swButton);
        _bandButtonGroup->addButton(swButton, 1000);
    }
    // VHF/UHF (2026-12-22): one "V/UHF" menu button after it; a band the radio cannot reach is greyed out.
    {
        auto* vhfButton = new QPushButton("V/UHF", bandRow);
        vhfButton->setObjectName("modeQuickButton");
        vhfButton->setCheckable(true);
        vhfButton->setToolTip("VHF and UHF bands (6m, 4m, 2m, 70cm) and PMR446. Greyed-out bands are beyond this radio.");
        auto* vhfMenu = new QMenu(vhfButton);
        for (int i = FirstVhfComboIndex(); BandForComboIndex(i); ++i) {
            QAction* action = vhfMenu->addAction(BandForComboIndex(i)->Name, this, [this, i] { _mainWindow->_bandCombo->setCurrentIndex(i); });
            action->setData(i);
        }
        connect(vhfMenu, &QMenu::aboutToShow, this, [this, vhfMenu] {
            for (QAction* action : vhfMenu->actions())
                action->setEnabled(BandForComboIndex(action->data().toInt())->DefaultHz <= _mainWindow->MaxTuneMhz() * 1e6);
        });
        vhfButton->setMenu(vhfMenu);
        bandRowLayout->addWidget(vhfButton);
        _bandButtonGroup->addButton(vhfButton, 1001);
    }
    headerGroupLayout->addWidget(bandRow);
    _bandRow = bandRow;
    SyncBandButtonsFromCombo();
    connect(_mainWindow->_bandCombo, &QComboBox::currentIndexChanged, this, &Rx1Window::SyncBandButtonsFromCombo);

    // Extra gap between the band and mode button clusters, 2026-09-17 (user:
    // "make the horizontal space between the modes and bands buttons
    // wider") - headerGroupLayout's own uniform 12px spacing (set above)
    // still applies between every other pair of children; this adds on top
    // of that one gap specifically, rather than widening every gap in the
    // row.
    headerGroupLayout->addSpacing(40);

    // Quick mode buttons, 2026-09-17 (user: "place buttons for the
    // different modes to the frequency readout window to the left side of
    // the frequency") - a fast-click alternative to ReceiverPanel's own
    // Mode combo (_mainWindow->_rxModeCombo), not a second independent mode
    // control: every click just drives that combo's setCurrentIndex, so
    // OnRxModeChanged and every persistence/restore path already wired to
    // it stays the single real source of truth (same "visual mirror, not a
    // parallel data path" pattern this app already uses for the EQ band
    // meters/VFO display). Indices match _rxModeCombo's own construction
    // order exactly (ReceiverPanel::BuildUiRx1). Checked state AND
    // enabled/disabled state are kept in sync from the combo by
    // SyncModeButtonsFromCombo - called on every currentIndexChanged AND
    // on the same 1s clockTimer tick below (the combo itself has no
    // "enabled changed" signal to hook directly, and its enabled state
    // flips on connect/disconnect, not just on a mode change).
    auto* modeRow = new QWidget(headerGroup);
    auto* modeRowLayout = new QHBoxLayout(modeRow);
    modeRowLayout->setContentsMargins(0, 0, 0, 0);
    modeRowLayout->setSpacing(3);
    _modeButtonGroup = new QButtonGroup(modeRow);
    static const std::pair<const char*, int> kModeQuickButtons[] = {
        {"LSB", 0}, {"USB", 1}, {"AM", 2}, {"FM", 3}, {"CW-L", 4}, {"CW-U", 5}, {"DIGU", 6}, {"DIGL", 7}, {"SAM", 8}, {"DSB", 9}, {"WFM", 10},
    };
    for (const auto& [label, comboIndex] : kModeQuickButtons) {
        auto* modeButton = new QPushButton(label, modeRow);
        modeButton->setObjectName("modeQuickButton");
        modeButton->setCheckable(true);
        if (comboIndex == 10) modeButton->setToolTip("Broadcast FM radio (mono), 88 to 108 MHz. Needs a receiver that tunes there: SDRplay or RTL-SDR.");
        modeRowLayout->addWidget(modeButton);
        _modeButtonGroup->addButton(modeButton, comboIndex);
        connect(modeButton, &QPushButton::clicked, this, [this, comboIndex] {
            if (_mainWindow->_freeDvEnabled.load()) _mainWindow->CloseFreeDvReporterWindow();
            if (_mainWindow->_freeDvEnabledCheck) _mainWindow->_freeDvEnabledCheck->setChecked(false);   // any other mode leaves FreeDV
            _mainWindow->_rxModeCombo->setCurrentIndex(comboIndex);
            SyncModeButtonsFromCombo();
        });
    }
    // DAB beside the modes. It is not an RX1 mode (it takes the receiver over, in its own window), so the button does not stay lit.
    auto* dabButton = new QPushButton("DAB", modeRow);
    dabButton->setObjectName("modeQuickButton");
    dabButton->setToolTip("Open DAB digital radio (SDRplay only). Press Start in the DAB window; the main connection pauses and comes back on Stop, and the frequency readout shows the DAB channel meanwhile. Opening DAB switches FreeDV off.");
    modeRowLayout->addWidget(dabButton);
    if (!ReceiverInstalled(kRadioTypeSdrPlay)) {
        dabButton->setEnabled(false);
        dabButton->setToolTip("DAB needs an SDRplay receiver: run the installer again and tick SDRplay support.");
    }
    connect(dabButton, &QPushButton::clicked, this, [this] { _mainWindow->ShowDabWindow(); });
    // FreeDV beside the modes: receive and transmit on RX1.
    auto* freeDvButton = new QPushButton("FreeDV", modeRow);
    freeDvButton->setObjectName("modeQuickButton");
    freeDvButton->setCheckable(true);
    modeRowLayout->addWidget(freeDvButton);
    _modeButtonGroup->addButton(freeDvButton, kFreeDvButtonId);
    connect(freeDvButton, &QPushButton::clicked, this, [this] {
        const bool wasOn = _mainWindow->_freeDvEnabled.load();
        _mainWindow->ToggleFreeDvMode();
        SyncModeButtonsFromCombo();
        if (!wasOn && _mainWindow->_freeDvEnabled.load()) _mainWindow->ShowFreeDvReporterWindow();   // switching on brings the Reporter up
    });
    if (_mainWindow->_freeDvEnabledCheck) {
        connect(_mainWindow->_freeDvEnabledCheck, &QCheckBox::toggled, this, &Rx1Window::SyncModeButtonsFromCombo);
    }
    // AF (RX1 volume) and Tuning Step now live on the main panel's top bar (user, 2026-10-23), so this row is only the mode buttons and can go
    // away completely when a HUD shows them (see SetQuickButtonsHidden).
    // RIT and IF Shift at the right-hand end of the mode buttons.
    modeRowLayout->addSpacing(12);
    modeRowLayout->addWidget(MakeRxOffsetButtons(modeRow, _mainWindow->_ritCheck, _mainWindow->_ritOffsetSlider, _mainWindow->_ifShiftSlider));
    headerGroupLayout->addWidget(modeRow);
    _modeRow = modeRow;

    // Same wider gap as between the band/mode clusters (see addSpacing(40)
    // above), 2026-09-17 (user: "apply that same space width between the
    // modes and frequency readout").

    // Frequency readout and signal meter, centred between the bands/modes and the right edge.
    auto* centerGroup = new QWidget(headerRow);
    auto* centerGroupLayout = new QHBoxLayout(centerGroup);
    _centerGroupLayout = centerGroupLayout;
    centerGroupLayout->setContentsMargins(0, 0, 0, 0);
    centerGroupLayout->setSpacing(40);
    centerGroupLayout->addWidget(_mainWindow->_vfoDisplay);
    _mainWindow->_sMeterBar->SetUiScale(1.5); // large signal readout (user, 2026-10-15)
    centerGroupLayout->addWidget(_mainWindow->_sMeterBar);

    // Filter Width / Tuning Step, moved here 2026-09-17 (user: "move filter
    // width tab and tuning step from rx1 to the right hand side of the
    // signal read out") - real MainWindow-member widgets
    // (ReceiverPanel::BuildUiRx1 constructs them but no longer adds them to
    // its own form - see that method's own remarks at each widget's
    // construction site), laid out fresh here in the SAME header row as the
    // VFO/Signal readout (not a second row below, unlike the AGC Mode/Auto
    // AGC/Step Atten/Notch-NR row added just above this same session -
    // "right hand side of the signal read out" reads as this row, not a
    // new one).

    _displayHideWidgets = {}; // Filter Width and Tuning Step moved to the controls row, which display mode hides as a whole

    SyncModeButtonsFromCombo();
    connect(_mainWindow->_rxModeCombo, &QComboBox::currentIndexChanged, this, &Rx1Window::SyncModeButtonsFromCombo);

    headerRowLayout->addStretch(1);   // the whole row (bands, modes, readout, signal) is centred horizontally (user, 2026-10-15)
    headerRowLayout->addWidget(headerGroup, 0);
    headerRowLayout->addSpacing(40);  // same gap between the modes and the frequency as between the bands and the modes (user, 2026-10-15)
    headerRowLayout->addWidget(centerGroup, 0);
    headerRowLayout->addStretch(1);

    // UTC + Local clock REMOVED, 2026-09-18 (user: "can you remove the
    // clocks from rx1 and then things might align" - it lived in
    // headerRowLayout directly, AFTER the second stretch above, pinned to
    // this row's own right edge rather than traveling with the centered
    // headerGroup - a real, asymmetric extra widget on the right side only,
    // which shifted headerGroup's own visual center left of the row's true
    // center. RX2's own headerRowLayout never had this extra widget, so its
    // identical addStretch/addWidget/addStretch centering read as genuinely
    // centered while RX1's own, otherwise-identical code did not - this was
    // the real cause, not a centering-logic difference between the two
    // windows). See this file's own git history for the clock's real
    // implementation (UTC/local time labels, OS-timezone-aware) if it's
    // ever wanted back - LogbookWindow's own local-time reference label
    // (logbook_window.cpp) reuses the same OS-timezone logic independently
    // and is unaffected by this removal.
    auto* clockTimer = new QTimer(this);
    // Drives the mode/band buttons' enabled state (see their own remarks
    // above) - kept even with the clock gone, still the periodic sync tick
    // those rely on.
    connect(clockTimer, &QTimer::timeout, this, &Rx1Window::SyncModeButtonsFromCombo);
    connect(clockTimer, &QTimer::timeout, this, &Rx1Window::SyncBandButtonsFromCombo);
    clockTimer->start(1000);

    outerLayout->addWidget(headerRow);

    // AGC Mode / Auto AGC / Step Atten / Notch-NR, moved here 2026-09-17
    // (user: "the agc mode / auto agc / step atten and notch / nr tabs can
    // be moved to the same panel as the frequency read out") - a second
    // row directly below headerRow, in this same window ("the same panel
    // as the frequency read out" - not squeezed into headerRow's own line,
    // which is already dense with band/mode buttons/VFO/meter). Every
    // widget here is still the real, single MainWindow-member control
    // (ReceiverPanel::BuildUiRx1 constructs them but no longer adds them to
    // its own form - see that method's own remarks at each widget's
    // construction site) - this is purely a "which container lays it out"
    // move, not a rewrite of what any control does. Notch/NR's old 2-3-row
    // wrapping (needed for the narrow left-hand panel) is dropped in favor
    // of one flat row - this header area is wide enough not to need it.
    // Step Atten's row is built fresh here too, replacing the old
    // ReceiverPanel::AddStepAttenRow() deferred-insert mechanism (no longer
    // needed now that this window is constructed well after
    // _stepAttenuateEnabledCheck/_stepAttenuateValueSpin already exist -
    // see MainWindow::BuildUi's own construction-order remarks).
    auto* controlsRow = new QWidget(central);
    auto* controlsRowLayout = new QHBoxLayout(controlsRow);
    controlsRowLayout->setContentsMargins(0, 0, 0, 0);
    controlsRowLayout->setSpacing(8);
    auto* rxLabel = MakeRowsMoveHandle(
        QString::fromUtf8("\xE2\x98\xB0 RX1"), [this]() -> QWidget* { return _mainWindow->_spectrumStack; },
        [this] { return _rowsOnSpectrumCheck && _rowsOnSpectrumCheck->isChecked(); },
        [this](bool on) { if (_rowsOnSpectrumCheck) _rowsOnSpectrumCheck->setChecked(on); }, controlsRow);
    rxLabel->setObjectName("sectionLabel"); // same orange-accent style as "Receive (RX1)"/"Spectrum" section headers
    // The title sits at the left of the window's top strip (user, 2026-11-27); dragging it still moves the button rows.
    if (auto* strip = titleBarWidget() ? qobject_cast<QHBoxLayout*>(titleBarWidget()->layout()) : nullptr) {
        rxLabel->setStyleSheet("background: transparent;");
        strip->insertWidget(0, rxLabel);
    } else {
        controlsRowLayout->addWidget(rxLabel);
    }
    // Centered horizontally, 2026-09-28 (user: "the second row of tabs in
    // the spectru window starting with agc mode can you center that row
    // horizontally") - a matching leading stretch to the trailing one this
    // row already had (controlsRowLayout->addStretch(1) further down),
    // sandwiching the actual control cluster between two equal stretches
    // instead of it hugging the left edge with empty space only on the
    // right.
    controlsRowLayout->addStretch(1);

    controlsRowLayout->addWidget(new QLabel("AGC Mode:", controlsRow));
    controlsRowLayout->addWidget(_mainWindow->_agcModeCombo);
    controlsRowLayout->addSpacing(20);

    controlsRowLayout->addWidget(new QLabel("Auto AGC:", controlsRow));
    controlsRowLayout->addWidget(_mainWindow->_autoAgcCheck);
    _mainWindow->_autoAgcCheck->setProperty("optionsMenuText", "Enable Auto AGC");   // "Enable" alone says nothing in a menu
    controlsRowLayout->addWidget(_mainWindow->_autoAgcShiftSpin);
    controlsRowLayout->addWidget(_mainWindow->_autoAgcAttackMsSpin);
    controlsRowLayout->addSpacing(20);

    controlsRowLayout->addWidget(new QLabel("Step Atten:", controlsRow));
    controlsRowLayout->addWidget(_mainWindow->_stepAttenuateEnabledCheck);
    _mainWindow->_stepAttenuateEnabledCheck->setProperty("optionsMenuText", "Enable Step Atten");
    controlsRowLayout->addWidget(_mainWindow->_stepAttenuateValueSpin);
    controlsRowLayout->addSpacing(20);

    // 2026-09-21 (user): the "Notch/NR:" label + adaptive Notch checkbox were replaced by the manual-notch
    // MNF / +MNF / Auto buttons (NotchOverlay owns them; the notch bands, drag and delete stay on the spectrum).
    // The NR Group dropdown right after stays, so NR/NR2/SNB/NB remain reachable. _notchFilterCheck stays as the
    // hidden data model.
    if (_mainWindow->_notchOverlay) controlsRowLayout->addWidget(_mainWindow->_notchOverlay->TakeControlBar());
    controlsRowLayout->addSpacing(12);

    // NR/NR2/SNB/NB1/NB2 consolidated into one dropdown, 2026-09-18 (user:
    // "the rx1 and rx2 panels are two wide to fit on the screen so we need
    // to make room... 1 drop down tab for NR NR2 SNB NB1 NB2 - try this on
    // rx1 first"). The five real widgets (_noiseReductionCheck/
    // _spectralNrCheck/_snbCheck/_nb1Check/_nb2Check) are completely
    // unchanged - same construction/connect/PersistCheck as always
    // (ReceiverPanel::BuildUiRx1) - this only changes WHERE they're shown:
    // each wrapped in a QWidgetAction so it's a real, independently-
    // clickable checkbox row inside a QMenu popup instead of 5 separate
    // inline checkboxes, collapsing ~5 widgets' worth of row width into
    // one compact button. QMenu doesn't auto-close when a QWidgetAction's
    // own embedded widget is clicked (only plain QAction triggers close
    // it) - exactly what a multi-select dropdown needs, confirmed Qt
    // behavior, not something extra wired here. Button label stays live-
    // updated with an active count so the current state is still
    // glanceable without opening the dropdown.
    auto* nrDropdownButton = new QToolButton(controlsRow);
    nrDropdownButton->setObjectName("rowDropdown");   // shaded like the other buttons (theme.hpp)
    nrDropdownButton->setToolTip("Noise reduction, noise blankers and the automatic notch. The number shows how many are on.");
    nrDropdownButton->setPopupMode(QToolButton::InstantPopup);
    auto* nrMenu = new QMenu(nrDropdownButton);
    // The adaptive Notch (ANF) lives in this dropdown now (user, 2026-09-21) - its old header checkbox was replaced by the MNF buttons.
    _mainWindow->_notchFilterCheck->setText("Notch (ANF)");
    const std::array<QCheckBox*, 10> nrChecks = {_mainWindow->_notchFilterCheck, _mainWindow->_noiseReductionCheck, _mainWindow->_spectralNrCheck,
                                                 _mainWindow->_snbCheck, _mainWindow->_nb1Check, _mainWindow->_nb2Check,
                                                 _mainWindow->_nnrCheck, // NNR (WDSP 2.10) added 2026-09-24
                                                 _mainWindow->_nr3Check, _mainWindow->_dfnCheck, _mainWindow->_nr4Check};
    // Each checkbox wrapped in its own small row widget rather than passed
    // to setDefaultWidget() bare, 2026-09-18 (user: "make sure when the
    // drop opens that the different tabs don not overlay on each other") -
    // a bare QCheckBox's own sizeHint was sized for this row's original
    // inline horizontal layout, not for stacking one-per-line inside a
    // QMenu; giving each one a real container with its own margins gives
    // QMenu a reliable per-row sizeHint to lay out against, the same safe
    // pattern the Squelch/AM Squelch dropdown just below already uses.
    for (auto* check : nrChecks) {
        auto* row = new QWidget(nrMenu);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(6, 2, 6, 2);
        rowLayout->addWidget(check);
        auto* action = new QWidgetAction(nrMenu);
        action->setDefaultWidget(row);
        nrMenu->addAction(action);
    }
    nrMenu->addSeparator();
    for (const auto kind : {MainWindow::AssistKind::Whistle, MainWindow::AssistKind::NoiseReduction}) { // not counted: they act by themselves
        auto* row = new QWidget(nrMenu);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(6, 2, 6, 2);
        rowLayout->addWidget(_mainWindow->MakeAssistCheck(0, kind, row));
        auto* action = new QWidgetAction(nrMenu);
        action->setDefaultWidget(row);
        nrMenu->addAction(action);
    }
    nrDropdownButton->setMenu(nrMenu);
    nrMenu->addAction("Effect meters...", _mainWindow, [mw = _mainWindow] { mw->ShowEffectMeters(); });
    auto updateNrDropdownLabel = [nrDropdownButton, nrChecks]() {
        int active = 0;
        for (auto* check : nrChecks) {
            if (check->isChecked()) active++;
        }
        nrDropdownButton->setText(QString("NR Group (%1) \xE2\x96\xBE").arg(active));
    };
    for (auto* check : nrChecks) connect(check, &QCheckBox::toggled, nrDropdownButton, updateNrDropdownLabel);
    updateNrDropdownLabel();
    controlsRowLayout->addWidget(nrDropdownButton);
    // Filter Width, then Tuning Step, sit between the NR Group and Squelch dropdowns (user, 2026-10-15; both used to be in the header row).
    controlsRowLayout->addSpacing(12);
    controlsRowLayout->addWidget(new QLabel("Filter Width:", controlsRow));
    controlsRowLayout->addWidget(_mainWindow->_rxFilterWidthSpin);
    controlsRowLayout->addWidget(_mainWindow->_rxFilterWidthPresetCombo);
    controlsRowLayout->addWidget(_mainWindow->_rxFilterFitButton);
    _mainWindow->_rxFilterWidthPresetCombo->setProperty("optionsMenuText", "Filter Width");
    controlsRowLayout->addSpacing(12); // (Tuning Step now sits beside the AF slider in modeRow)

    // MNF (fixed notch) / Notch list, moved here 2026-09-18 (user: "rx2 the
    // row starting with agc mode has more controls than rx1 has on the
    // same row so we need to have them same controls in rx1") - these were
    // sitting in the main NN-SDR(C++23) top bar instead (see MainWindow::
    // BuildUi's own remarks for why that was a scope mismatch), while
    // Rx2Window's own controlsRow2 already had its own MNF/Notch mirror
    // right here, in this same relative position. Real MainWindow-member
    // widgets (ReceiverPanel::BuildUiRx1 constructs them but doesn't add
    // them to its own form), same "which container lays it out" move as
    // everything else in this row.
    // 2026-09-21: the MNF/Notch widgets are no longer laid out here - the on-spectrum MNF / +MNF / Auto buttons
    // and per-notch x (NotchOverlay) replaced them. The MainWindow-member widgets still exist as the hidden data
    // model (persistence, MIDI/touch, the overlay drives them).

    // Squelch (SSQL) / AM Squelch (AMSQ) consolidated into one dropdown,
    // 2026-09-18 (user: "can you do the same for the squelch control tabs"
    // - same consolidation just applied to NR/NR2/SNB/NB1/NB2 above, see
    // that block's own remarks for the full "why" - RX1/RX2's panels were
    // too wide to fit on screen). Real widgets (_squelchEnabledCheck/
    // _squelchThresholdSpin/_amSquelchEnabledCheck/_amSquelchThresholdSpin/
    // _amSquelchMaxTailSpin) are completely unchanged - each group's own
    // label+controls row is wrapped as one compound widget (matching
    // exactly how it used to lay out inline) inside its own QWidgetAction,
    // with a separator between the two groups so they still read as two
    // distinct WDSP features, not one merged control.
    controlsRowLayout->addSpacing(20);
    auto* squelchDropdownButton = new QToolButton(controlsRow);
    squelchDropdownButton->setObjectName("rowDropdown");   // shaded like the other buttons (theme.hpp)
    squelchDropdownButton->setToolTip("Squelch silences the audio when no signal is there. The number shows how many are on.");
    squelchDropdownButton->setPopupMode(QToolButton::InstantPopup);
    auto* squelchMenu = new QMenu(squelchDropdownButton);

    auto* squelchRow = new QWidget(squelchMenu);
    auto* squelchRowLayout = new QHBoxLayout(squelchRow);
    squelchRowLayout->setContentsMargins(6, 2, 6, 2); // real per-row margins, same overlap-avoidance reasoning as the NR Group dropdown just above
    squelchRowLayout->addWidget(new QLabel("Squelch:", squelchRow));
    squelchRowLayout->addWidget(_mainWindow->_squelchEnabledCheck);
    squelchRowLayout->addWidget(_mainWindow->_squelchThresholdSpin);
    auto* squelchRowAction = new QWidgetAction(squelchMenu);
    squelchRowAction->setDefaultWidget(squelchRow);
    squelchMenu->addAction(squelchRowAction);

    squelchMenu->addSeparator();

    auto* amSquelchRow = new QWidget(squelchMenu);
    auto* amSquelchRowLayout = new QHBoxLayout(amSquelchRow);
    amSquelchRowLayout->setContentsMargins(6, 2, 6, 2);
    amSquelchRowLayout->addWidget(new QLabel("AM Squelch:", amSquelchRow));
    amSquelchRowLayout->addWidget(_mainWindow->_amSquelchEnabledCheck);
    amSquelchRowLayout->addWidget(_mainWindow->_amSquelchThresholdSpin);
    amSquelchRowLayout->addWidget(_mainWindow->_amSquelchMaxTailSpin);
    auto* amSquelchRowAction = new QWidgetAction(squelchMenu);
    amSquelchRowAction->setDefaultWidget(amSquelchRow);
    squelchMenu->addAction(amSquelchRowAction);

    squelchMenu->addSeparator();
    auto* autoLevelRow = new QWidget(squelchMenu);
    auto* autoLevelRowLayout = new QHBoxLayout(autoLevelRow);
    autoLevelRowLayout->setContentsMargins(6, 2, 6, 2);
    autoLevelRowLayout->addWidget(_mainWindow->MakeAssistCheck(0, MainWindow::AssistKind::SquelchLevel, autoLevelRow));
    auto* autoLevelRowAction = new QWidgetAction(squelchMenu);
    autoLevelRowAction->setDefaultWidget(autoLevelRow);
    squelchMenu->addAction(autoLevelRowAction);

    squelchDropdownButton->setMenu(squelchMenu);
    auto updateSquelchDropdownLabel = [squelchDropdownButton, mw = _mainWindow]() {
        int active = (mw->_squelchEnabledCheck->isChecked() ? 1 : 0) + (mw->_amSquelchEnabledCheck->isChecked() ? 1 : 0);
        squelchDropdownButton->setText(QString("Squelch (%1) \xE2\x96\xBE").arg(active));
    };
    connect(_mainWindow->_squelchEnabledCheck, &QCheckBox::toggled, squelchDropdownButton, updateSquelchDropdownLabel);
    connect(_mainWindow->_amSquelchEnabledCheck, &QCheckBox::toggled, squelchDropdownButton, updateSquelchDropdownLabel);
    updateSquelchDropdownLabel();
    controlsRowLayout->addWidget(squelchDropdownButton);

    // AF (RX1 volume), moved here 2026-09-17 (user: "move the af slider in
    // the nn sdr(c++23) to the same position in rx1 as we did in rx2") -
    // real MainWindow-member slider (constructed unconditionally in
    // MainWindow::BuildUi, formerly added to the top bar - see
    // _volumeSlider's own remarks there), same far-right-of-this-row
    // placement as RX2's own identical move just before this. Now sits
    // after Squelch/AM Squelch too (2026-09-18 move above), still the
    // rightmost real control before the trailing stretch.
    // (AF slider now lives beside the mode buttons - see modeRow above.)
    controlsRowLayout->addStretch(1);
    outerLayout->addWidget(controlsRow);
    _controlsRow = controlsRow;

    // Receiver panel (_receiverPanel, its scroll wrapper, and the collapse/
    // expand toggle that used to sit between it and the spectrum) REMOVED
    // entirely, 2026-09-18 (user: "remove that actual panel" - after
    // confirming ReceiverPanel::BuildUiRx1's own "Receive (RX1)" form,
    // rxForm, had ended up with every single row moved out of it over the
    // course of this session's header/top-bar reorg, leaving a completely
    // empty scrollable box still taking up real width). Same "empty
    // container gets removed, not left as dead UI" precedent the old Quick
    // Controls group's own removal already set here (2026-09-13, see this
    // method's own former remarks in git history for that one) - nothing
    // left in this panel to collapse either, so the toggle goes with it.
    // _receiverPanel itself (MainWindow::_receiverPanel) is still
    // constructed as always by MainWindow::BuildUi - ReceiverPanel::
    // BuildUiRx1 still builds every real widget still in use elsewhere
    // (headerRow/controlsRow above, the main window's own top bar) - just
    // never embedded in any visible layout now, same "constructed but not
    // shown" idiom this file's own _weatherBadgeButton etc already use.
    // Real bug found+fixed 2026-09-18 (user: "there seems to be something
    // overlayed on the left side" of the main NN-SDR(C++23) window) -
    // _receiverPanel is parented directly to MainWindow's own `central`
    // widget (see its own construction site, main_window.cpp), NOT to
    // this window - skipping receiverScroll->setWidget() alone left it
    // with a parent but no layout membership, the exact "defaults to
    // visible at (0,0) relative to its parent" bug this comment block's
    // own neighbor already cites for _weatherBadgeButton, except here
    // "its parent" is the MAIN window's central widget, not Rx1Window -
    // so the orphaned panel (and its own still-unhidden RIT/IF Shift
    // rows, main_window.hpp's own _ritCheck/_ifShiftSlider etc - real
    // widgets never added to any layout since 2026-09-17, previously
    // harmless while sitting inertly inside a real, embedded, scrolled
    // panel) rendered as a stray overlay directly on the main window
    // instead. Explicit hide() required, exactly like _weatherBadgeButton.
    _mainWindow->_receiverPanel->hide();
    // Spectrum/waterfall stack now gets the window's full width instead of
    // sharing it with the (formerly ~480px) receiver panel column.
    outerLayout->addWidget(_mainWindow->_spectrumGroup, 1);

    setWidget(central);
    // Where the button group is: never shown itself, it holds the choice for the grip and for the spectrum's right-click menu.
    _rowsOnSpectrumCheck = new QCheckBox(this);
    _rowsOnSpectrumCheck->setObjectName("rowsOnSpectrumCheck");
    _rowsOnSpectrumCheck->hide();
    _rowsOnSpectrumCheck->setChecked(QSettings().value("gui/rx1ControlsOnSpectrum", true).toBool());
    connect(_rowsOnSpectrumCheck, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("gui/rx1ControlsOnSpectrum", on);
        ApplyControlsPlacement(on);
    });
    ApplyFrequencyReadoutPlacement(QSettings().value("gui/freqReadoutOnSpectrum", true).toBool());
    ApplyControlsPlacement(_rowsOnSpectrumCheck->isChecked());
    // Right-click anywhere on the receiver window where nothing else uses the click (the spectrum has its own, longer menu).
    EnableWindowOptionsMenu(this, {false, {}, {{"RX1 buttons on the spectrum", [this]() -> QWidget* { return _rowsOnSpectrumCheck; }},
        {"Frequency readout and signal meter on the spectrum", [this]() -> QWidget* {
             return _mainWindow->_settingsWindow ? _mainWindow->_settingsWindow->findChild<QCheckBox*>("freqOnSpectrumCheck") : nullptr; }},
        {"RX1 3D waterfall", [this]() -> QWidget* { return _mainWindow->_waterfall3DEnabledCheck; }},
        {"Meter style", [this]() -> QWidget* { return _mainWindow->_meterStyleCombo; }}}, false, {}, {ReceiverLink(1), MeterLookLink()},
        [this](QMenu& menu) { AddWindowMenuItems(menu); }});
}

void Rx1Window::SyncModeButtonsFromCombo() {
    QComboBox* combo = _mainWindow->_rxModeCombo;
    if (!combo || !_modeButtonGroup) return;
    const bool freeDv = _mainWindow->_freeDvEnabledCheck && _mainWindow->_freeDvEnabledCheck->isChecked();
    if (QAbstractButton* button = _modeButtonGroup->button(freeDv ? kFreeDvButtonId : combo->currentIndex())) {
        button->setChecked(true);
    }
    // WFM (10) is only for a receiver that tunes there.
    static const bool wfm = ReceiverInstalled(kRadioTypeSdrPlay) || ReceiverInstalled(kRadioTypeRtlSdr);
    for (QAbstractButton* button : _modeButtonGroup->buttons()) {
        button->setEnabled(combo->isEnabled() && (wfm || _modeButtonGroup->id(button) != 10));
    }
}

void Rx1Window::SyncBandButtonsFromCombo() {
    QComboBox* combo = _mainWindow->_bandCombo;
    if (!combo || !_bandButtonGroup) return;
    const int current = combo->currentIndex();
    const bool shortwave = current >= static_cast<int>(kBands.size());
    if (QAbstractButton* button = _bandButtonGroup->button(current >= FirstVhfComboIndex() ? 1001 : shortwave ? 1000 : current)) {
        button->setChecked(true);
    }
    for (QAbstractButton* button : _bandButtonGroup->buttons()) {
        button->setEnabled(combo->isEnabled());
    }
}

void Rx1Window::SetQuickButtonsHidden(bool bands, bool modes) {
    if (bands == _hideBands && modes == _hideModes) return;
    _hideBands = bands;
    _hideModes = modes;
    ApplyQuickButtonHiding();
}

// Both rows hold only buttons now (AF and Tuning Step moved to the main panel), so a HUD that shows them takes the whole row away.
void Rx1Window::ApplyQuickButtonHiding() {
    if (_bandRow && !_displayOnly) _bandRow->setVisible(!_hideBands);
    if (_modeRow && !_displayOnly) _modeRow->setVisible(!_hideModes);
}

void Rx1Window::SetDisplayOnly(bool on) {
    if (on == _displayOnly) return;
    _displayOnly = on;
    if (on) {
        QList<QWidget*> targets = {_bandRow, _modeRow, _controlsRow, _mainWindow->_zoomPanRow};
        targets << _displayHideWidgets;
        if (titleBarWidget()) targets << titleBarWidget();
        for (QWidget* w : targets) {
            if (w && !w->isHidden()) {
                w->hide();
                _hiddenByDisplayMode << w;
            }
        }
        _spectrumGroupTitle = _mainWindow->_spectrumGroup->title();
        _mainWindow->_spectrumGroup->setTitle(QString());
    } else {
        for (const auto& w : _hiddenByDisplayMode) {
            if (w) w->show();
        }
        _hiddenByDisplayMode.clear();
        _mainWindow->_spectrumGroup->setTitle(_spectrumGroupTitle);
        ApplyQuickButtonHiding();   // a HUD that shows the buttons still keeps the originals hidden
    }
}

} // namespace hl2::gui

namespace hl2::gui {

void Rx1Window::ApplyFrequencyReadoutPlacement(bool onSpectrum) {
    // The frequency readout AND the signal meter both move over the spectrum (user, 2026-10-15: saves header space).
    QWidget* centerGroup = _centerGroupLayout ? _centerGroupLayout->parentWidget() : nullptr;
    _readoutOnSpectrum = onSpectrum;
    if (onSpectrum) {
        PlaceVfoOnSpectrum(_mainWindow->_vfoDisplay, _mainWindow->_spectrumGroup, _mainWindow->_sMeterBar, _mainWindow->_spectrumStack);
        if (centerGroup) centerGroup->hide(); // nothing left in the header's centre group
    } else {
        ReleaseVfoFromSpectrum(_mainWindow->_vfoDisplay, _mainWindow->_sMeterBar);
        if (_centerGroupLayout) {
            _mainWindow->_vfoDisplay->setParent(centerGroup);
            _mainWindow->_sMeterBar->setParent(centerGroup);
            _centerGroupLayout->insertWidget(0, _mainWindow->_vfoDisplay);
            _centerGroupLayout->insertWidget(1, _mainWindow->_sMeterBar);
            _mainWindow->_vfoDisplay->show();
            _mainWindow->_sMeterBar->show();
            centerGroup->show();
        }
    }
    UpdateHeaderRowVisibility();
}

// The band / mode buttons and the AGC ... Squelch row, moved as one group: onto the spectrum below the readout, or above it in the
// header (user, 2026-11-26). The grip at the start of the second row, or the spectrum's right-click menu, moves it.
void Rx1Window::ApplyControlsPlacement(bool onSpectrum) {
    QWidget* headerGroup = _bandRow ? _bandRow->parentWidget() : nullptr;
    QWidget* centerGroup = _centerGroupLayout ? _centerGroupLayout->parentWidget() : nullptr;
    QWidget* headerRow = centerGroup ? centerGroup->parentWidget() : nullptr;
    QWidget* host = _mainWindow->_spectrumGroup;
    if (!headerGroup || !headerRow || !_controlsRow || !host) return;
    // The header group is either on the spectrum's box or in the header row.
    const bool there = headerGroup->parentWidget() == host;
    if (onSpectrum && !there) {
        PlaceRowsOnSpectrum(host, _mainWindow->_spectrumStack, {headerGroup, _controlsRow},
                            {_mainWindow->_vfoDisplay, _mainWindow->_sMeterBar});
    } else if (!onSpectrum && there) {
        ReleaseRowsFromSpectrum(host);
        const bool headerHidden = headerGroup->testAttribute(Qt::WA_WState_ExplicitShowHide) && headerGroup->isHidden();
        const bool controlsHidden = _controlsRow->testAttribute(Qt::WA_WState_ExplicitShowHide) && _controlsRow->isHidden();
        static_cast<QBoxLayout*>(headerRow->layout())->insertWidget(1, headerGroup, 0);
        auto* outer = static_cast<QBoxLayout*>(widget()->layout());
        outer->insertWidget(outer->indexOf(headerRow) + 1, _controlsRow);
        headerGroup->setVisible(!headerHidden);
        _controlsRow->setVisible(!controlsHidden);
    }
    UpdateHeaderRowVisibility();
}

// The header row takes no room when both the readout and the button group are on the spectrum.
void Rx1Window::UpdateHeaderRowVisibility() {
    QWidget* centerGroup = _centerGroupLayout ? _centerGroupLayout->parentWidget() : nullptr;
    QWidget* headerRow = centerGroup ? centerGroup->parentWidget() : nullptr;
    if (!headerRow) return;
    const bool rowsThere = _bandRow && _bandRow->parentWidget() && _bandRow->parentWidget()->parentWidget() == _mainWindow->_spectrumGroup;
    headerRow->setVisible(!(_readoutOnSpectrum && rowsThere));
}

} // namespace hl2::gui
