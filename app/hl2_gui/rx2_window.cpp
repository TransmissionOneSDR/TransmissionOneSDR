#include "rx2_window.hpp"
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
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QShowEvent>
#include <QSizePolicy>
#include <QSpinBox>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>
#include <QWidgetAction>

#include <QGroupBox>

#include <QMessageBox>

#include "main_window.hpp"
#include "rx1_window.hpp"   // RxLiveDockAllowed
#include "meter_widget.hpp"
#include "receiver_panel.hpp"
#include "theme.hpp"
#include <QStackedWidget>
#include "vfo_display.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace hl2::gui {

Rx2Window::Rx2Window(MainWindow* mainWindow, QWidget* parent)
    : QDockWidget(parent), _mainWindow(mainWindow) {
    setObjectName("rx2Dock"); // required for QMainWindow::saveState()/restoreState() to identify this dock widget
    // Unlike Rx1Window, DockWidgetClosable stays - RX2 is a real receiver
    // but an opt-in second one (see this class's own header remarks), same
    // as its title bar always having had a close button (closing just
    // hides it, unrelated to the live-reparenting crash below - see
    // Rx2Window::closeEvent). Docked-vs-floating placement and geometry
    // are decided by MainWindow::BuildUi's own addDockWidget/setFloating
    // call (first run) or MainWindow::restoreState (a previously saved
    // layout, applied once from MainWindow::showEvent) - not by dragging
    // this dock's own title bar.
    //
    // 2026-09-04: DockWidgetMovable/DockWidgetFloatable (which together
    // gave the drag-to-dock/undock behavior) removed - see Rx1Window's
    // own identical remarks for the full crash investigation this avoids.
    setFeatures(QDockWidget::DockWidgetClosable);
    setAllowedAreas(Qt::AllDockWidgetAreas);
    BuildUi();

#ifdef _WIN32
    // Stay visible when the main window is minimized, 2026-09-06 - see
    // Rx1Window's own identical remarks for the full reasoning (native
    // Win32 owned-window minimize cascade, unrelated to the live-
    // reparenting crash documented above).
    connect(this, &QDockWidget::topLevelChanged, this, [this](bool floating) {
        if (!floating) return;
        QTimer::singleShot(0, this, [this] { if (isFloating()) SetWindowLongPtr(reinterpret_cast<HWND>(winId()), GWLP_HWNDPARENT, 0); });   // re-checked: a saved layout may have docked it since
    });
    if (isFloating()) {
        QTimer::singleShot(0, this, [this] { if (isFloating()) SetWindowLongPtr(reinterpret_cast<HWND>(winId()), GWLP_HWNDPARENT, 0); });   // re-checked: a saved layout may have docked it since
    }
#endif
}

// RX2 must always be its own window, never embedded in the main window (reported on a shared-graphics mini PC, where
// hiding/showing RX2 - e.g. WSPR on RX2 - left it attached to the main window). Every show: if a saved layout or a
// recreated native window left it docked, float it again; if floating, drop the Windows owner link again, since Qt
// restores it whenever the native window is recreated (the one-time clear in the constructor does not survive that).
void Rx2Window::showEvent(QShowEvent* event) {
    QDockWidget::showEvent(event);
    QTimer::singleShot(0, this, [this] {
        if (!isFloating() && !RxLiveDockAllowed()) {   // with live docking on, a docked RX2 is the operator's own choice
            setFloating(true);
            if (!isVisible()) show();
        }
#ifdef _WIN32
        if (isFloating() && isVisible()) SetWindowLongPtr(reinterpret_cast<HWND>(winId()), GWLP_HWNDPARENT, 0);
#endif
    });
}

void Rx2Window::closeEvent(QCloseEvent* event) {
    // "shown" persisted in MainWindow's own destructor, not here - see its
    // own remarks (this closeEvent also fires on whole-app quit, not just a
    // user closing this one window). Hidden, not destroyed - same pattern
    // as every other floating window in this app.
    //
    // Real bug fixed 2026-09-09 (user: "when i close rx2 make sure it
    // properly closes") - this used to ONLY hide the window, leaving RX2
    // fully running behind the scenes: still negotiated with the hardware,
    // _rx2 still processing every sample, _player2 still playing audio to
    // a device the user can no longer see or control, and the "Enable
    // RX2" checkbox on RX1's own panel left checked/ON despite the window
    // being gone - a real resource leak and a confusing, inconsistent
    // on-screen state, not just a cosmetic gap. Un-checking that checkbox
    // here reuses OnRx2EnabledToggled's own already-correct teardown
    // (same live receiver-count renegotiation this session's own earlier
    // fix added, plus the pre-existing _player2 teardown) instead of
    // duplicating any of that logic - this closeEvent firing during
    // whole-app quit too is harmless, MainWindow::Disconnect() already
    // tears everything down unconditionally moments later either way.
    // Guarded on the checkbox actually being checked so an ALREADY-closed
    // RX2 (this closeEvent firing a second time, e.g. from whole-app quit
    // right after a user close) doesn't uselessly re-run the toggle.
    if (_mainWindow->_rx2EnabledCheck && _mainWindow->_rx2EnabledCheck->isChecked()) {
        _mainWindow->_rx2EnabledCheck->setChecked(false);
    }
    event->ignore();
    hide();
}

void Rx2Window::ToggleFloating() {
    if (!RxLiveDockAllowed()) {
        QMessageBox::information(this, "RX2", "Docking and floating while running is switched off. Tick \"Let RX1 and RX2 dock and float while running\" in Settings > Display to use it.");
        return;
    }
    setAllowedAreas(Qt::AllDockWidgetAreas);   // MainWindow keeps these floating-only while the option is off
    _mainWindow->MoveRxDockSafely(2, [this] { setFloating(!isFloating()); });
}

void Rx2Window::AddWindowMenuItems(QMenu& menu) {
    QAction* dock = menu.addAction(isFloating() ? "Dock RX2 into the main window" : "Float RX2 as its own window");
    // Later: docking moves the very widgets the menu was opened on.
    connect(dock, &QAction::triggered, this, [this] { QTimer::singleShot(0, this, [this] { ToggleFloating(); }); });
    connect(menu.addAction("Minimize RX2 (it keeps running; View > Show RX2 brings it back)"), &QAction::triggered, this, [this] { hide(); });
    connect(menu.addAction("Switch RX2 off"), &QAction::triggered, this, [this] { QTimer::singleShot(0, this, [this] { close(); }); });
}

void Rx2Window::BuildUi() {
    setWindowTitle("Transmission One SDR RX2");
    setProperty("MainGradient", true);   // takes the optional gradient background (theme.hpp MainWindowStyleSheet)
    setStyleSheet(MainWindowStyleSheet());

    // Custom title bar - see Rx1Window::BuildUi's own identical remarks for
    // why (2026-09-01). Unlike RX1's, this one also gets a real close
    // button (this window IS closable, see this class's own header
    // remarks) - clicking it calls close(), which fires this class's own
    // closeEvent (ignore()+hide(), same hide-not-destroy pattern as every
    // other floating window here).
    //
    // No text label here - see Rx1Window::BuildUi's own identical remarks
    // (2026-09-01, moved into the body instead, stacked above the VFO/
    // Signal row).
    auto* titleBar = new QWidget(this);
    titleBar->setObjectName("dockTitleBar");
    auto* titleBarLayout = new QHBoxLayout(titleBar);
    // Margins 10,2,4,2 and smaller icons, not the original 10,4,4,4 +
    // default icon size, 2026-09-17 - RX2 mirror of Rx1Window::BuildUi's
    // own identical shrink (see that file's own remarks, including why
    // theme.hpp's shared dockTitleButton padding was left untouched).
    titleBarLayout->setContentsMargins(10, 2, 4, 2);
    titleBarLayout->addStretch(1);
    auto* floatButton = new QToolButton(titleBar);
    floatButton->setToolTip("Floats this receiver in its own window, or docks it back.");
    floatButton->setObjectName("dockTitleButton");
    floatButton->setIconSize(QSize(12, 12));
    floatButton->setIcon(style()->standardIcon(QStyle::SP_TitleBarNormalButton));
    // Live float/dock toggling DISABLED, 2026-09-07 - see Rx1Window::
    // BuildUi's own identical remarks (rx1_window.cpp) for the full
    // root-caused story (three separate same-day fix attempts, each
    // confirmed via a real WinDbg stack trace to fail on the very next
    // live reproduction - a genuinely unfixable-from-here Qt/NVIDIA
    // driver interaction, same class as the earlier driver-crash investigation's
    // own drag-to-float removal). Kept
    // visible but disabled, this dock's own _spectrumGroup2.
    // RE-ENABLED 2026-11-11 at the user's request (live dock/float, accepting the crash risk described in Rx1Window); see RxLiveDockAllowed.
    floatButton->setAccessibleName("Dock or float this receiver window");
    floatButton->setAutoRaise(true);
    connect(floatButton, &QToolButton::clicked, this, [this] { ToggleFloating(); });
    titleBarLayout->addWidget(floatButton);
    // Minimize, 2026-10-02 (user: "add a minimize option" - they wanted to
    // tuck this window away, e.g. while running WSPR on RX2, without the
    // close button's own side effect of disabling RX2 entirely). A plain
    // hide() rather than close() - deliberately bypasses closeEvent, so
    // RX2 keeps running fully in the background exactly as it was
    // (nothing un-checks "Enable RX2", nothing tears down). Bring it back
    // via View > Show RX2 (MainWindow::ShowRx2Window) - the "Enable RX2"
    // checkbox itself doesn't need touching since it was never unchecked.
    auto* minimizeButton = new QToolButton(titleBar);
    minimizeButton->setToolTip("Hides the receiver 2 window.");
    minimizeButton->setObjectName("dockTitleButton");
    minimizeButton->setIconSize(QSize(12, 12));
    minimizeButton->setIcon(style()->standardIcon(QStyle::SP_TitleBarMinButton));
    minimizeButton->setAccessibleName("Minimize RX2, keeps running in the background");
    minimizeButton->setAutoRaise(true);
    connect(minimizeButton, &QToolButton::clicked, this, [this] { hide(); });
    titleBarLayout->addWidget(minimizeButton);
    auto* closeButton = new QToolButton(titleBar);
    closeButton->setToolTip("Closes the receiver 2 window.");
    closeButton->setObjectName("dockTitleButton");
    closeButton->setIconSize(QSize(12, 12));
    closeButton->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton));
    closeButton->setAccessibleName("Disable RX2");
    closeButton->setAutoRaise(true);
    connect(closeButton, &QToolButton::clicked, this, &Rx2Window::close);
    titleBarLayout->addWidget(closeButton);
    setTitleBarWidget(titleBar);

    auto* central = new QWidget(this);
    auto* outerLayout = new QVBoxLayout(central);
    outerLayout->setContentsMargins(4, 4, 4, 4);
    outerLayout->setSpacing(6);

    // Frequency + S-meter header - see Rx1Window::BuildUi's own identical
    // remarks (2026-09-01, "both rx1 and rx2 need the frequency and signal
    // meter in their own panels", then switched to side-by-side, then
    // centered horizontally, then the "Transmission One SDR RX2" label moved here from
    // the title bar, all later the same day) for the full reasoning.
    auto* headerRow = new QWidget(central);
    auto* headerRowLayout = new QHBoxLayout(headerRow);
    headerRowLayout->setContentsMargins(0, 0, 0, 0);
    auto* headerGroup = new QWidget(headerRow);
    auto* headerGroupLayout = new QHBoxLayout(headerGroup);
    headerGroupLayout->setContentsMargins(0, 0, 0, 0);
    headerGroupLayout->setSpacing(12);
    // The "RX2" label sits at the left of the AGC Mode row below, not above it (user, 2026-10-26).

    // Quick band/mode buttons + wider inter-cluster gaps + UTC/Local clock,
    // 2026-09-17 - exact RX2 mirror of Rx1Window::BuildUi's own identical
    // block (see that file's own remarks for the full story/reasoning of
    // each piece); only the target widgets differ (_bandCombo2/
    // _rxModeCombo2/_vfoDisplay2/_sMeterBar2 instead of RX1's own).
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
                [this, comboIndex] { _mainWindow->_bandCombo2->setCurrentIndex(comboIndex); });
    }
    // Shortwave broadcast bands: same "SW" menu button as RX1 (the BandForComboIndex entries after the ham bands).
    {
        auto* swButton = new QPushButton("SW", bandRow);
        swButton->setObjectName("modeQuickButton");
        swButton->setCheckable(true);
        auto* swMenu = new QMenu(swButton);
        for (int i = static_cast<int>(kBands.size()); i < FirstVhfComboIndex(); ++i) {
            const Band* band = BandForComboIndex(i);
            swMenu->addAction(band->Name, this, [this, i] { _mainWindow->_bandCombo2->setCurrentIndex(i); });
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
        vhfButton->setToolTip("VHF and UHF bands (6m, 4m, 2m, 70cm) and PMR446 for receiver 2. Greyed-out bands are beyond this radio.");
        auto* vhfMenu = new QMenu(vhfButton);
        for (int i = FirstVhfComboIndex(); BandForComboIndex(i); ++i) {
            QAction* action = vhfMenu->addAction(BandForComboIndex(i)->Name, this, [this, i] { _mainWindow->_bandCombo2->setCurrentIndex(i); });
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
    connect(_mainWindow->_bandCombo2, &QComboBox::currentIndexChanged, this, &Rx2Window::SyncBandButtonsFromCombo);

    headerGroupLayout->addSpacing(40);

    auto* modeRow = new QWidget(headerGroup);
    auto* modeRowLayout = new QHBoxLayout(modeRow);
    modeRowLayout->setContentsMargins(0, 0, 0, 0);
    modeRowLayout->setSpacing(3);
    _modeButtonGroup = new QButtonGroup(modeRow);
    static const std::pair<const char*, int> kModeQuickButtons[] = {
        {"LSB", 0}, {"USB", 1}, {"AM", 2}, {"FM", 3}, {"CW-L", 4}, {"CW-U", 5}, {"DIGU", 6}, {"DIGL", 7}, {"SAM", 8}, {"DSB", 9},
    };
    for (const auto& [label, comboIndex] : kModeQuickButtons) {
        auto* modeButton = new QPushButton(label, modeRow);
        modeButton->setObjectName("modeQuickButton");
        modeButton->setCheckable(true);
        modeRowLayout->addWidget(modeButton);
        _modeButtonGroup->addButton(modeButton, comboIndex);
        connect(modeButton, &QPushButton::clicked, this,
                [this, comboIndex] { _mainWindow->_rxModeCombo2->setCurrentIndex(comboIndex); });
    }
    // AF (RX2 volume) and Tuning Step now live on the main panel's top bar (user, 2026-10-23); see Rx1Window.
    // RIT and IF Shift at the right-hand end of the mode buttons.
    modeRowLayout->addSpacing(12);
    modeRowLayout->addWidget(MakeRxOffsetButtons(modeRow, _mainWindow->_ritCheck2, _mainWindow->_ritOffsetSlider2, _mainWindow->_ifShiftSlider2));
    headerGroupLayout->addWidget(modeRow);
    _modeRow = modeRow;
    SyncModeButtonsFromCombo();
    connect(_mainWindow->_rxModeCombo2, &QComboBox::currentIndexChanged, this, &Rx2Window::SyncModeButtonsFromCombo);


    // Frequency readout and signal meter, centred between the bands/modes and the right edge.
    auto* centerGroup = new QWidget(headerRow);
    auto* centerGroupLayout = new QHBoxLayout(centerGroup);
    _centerGroupLayout = centerGroupLayout;
    centerGroupLayout->setContentsMargins(0, 0, 0, 0);
    centerGroupLayout->setSpacing(40);
    centerGroupLayout->addWidget(_mainWindow->_vfoDisplay2);
    _mainWindow->_sMeterBar2->SetUiScale(1.5); // large signal readout (user, 2026-10-15)
    centerGroupLayout->addWidget(_mainWindow->_sMeterBar2);

    // Filter Width / Tuning Step, moved here 2026-09-17 - RX2 mirror of
    // Rx1Window::BuildUi's own identical move (see that file's own
    // remarks), same "same header row, right after the S-meter" placement.

    _displayHideWidgets = {}; // Filter Width and Tuning Step moved to the controls row, which display mode hides as a whole

    headerRowLayout->addStretch(1);   // the whole row (bands, modes, readout, signal) is centred horizontally (user, 2026-10-15)
    headerRowLayout->addWidget(headerGroup, 0);
    headerRowLayout->addSpacing(40);  // same gap between the modes and the frequency as between the bands and the modes (user, 2026-10-15)
    headerRowLayout->addWidget(centerGroup, 0);
    headerRowLayout->addStretch(1);

    // No clock here, 2026-09-17 (user: "no need to add the clocks to rx2")
    // - RX1's own header clock was removed entirely on 2026-09-18 (user:
    // "remove the clocks from rx1" - it was sitting in headerRowLayout
    // AFTER the centering stretches, an asymmetric extra widget that
    // shifted RX1's own headerGroup off-center while RX2's identical
    // centering code, with nothing extra here, read as genuinely centered -
    // see Rx1Window::BuildUi's own remarks for the full story), so both
    // windows are symmetric again with neither having a clock.
    // This periodic tick still exists for the same reason RX1's does: the
    // band/mode combos' enabled state flips on connect/disconnect with no
    // signal of its own to hook, so SyncModeButtonsFromCombo/
    // SyncBandButtonsFromCombo need a poll, not just currentIndexChanged.
    auto* buttonSyncTimer = new QTimer(this);
    connect(buttonSyncTimer, &QTimer::timeout, this, &Rx2Window::SyncModeButtonsFromCombo);
    connect(buttonSyncTimer, &QTimer::timeout, this, &Rx2Window::SyncBandButtonsFromCombo);
    buttonSyncTimer->start(1000);

    outerLayout->addWidget(headerRow);

    // AGC Mode / Auto AGC / Step Atten (mirror) / Notch-NR, moved here
    // 2026-09-17 - RX2 mirror of Rx1Window::BuildUi's own identical row
    // (see that file's own remarks for the full reasoning). No NB1/NB2
    // here - RX2 never got those (see main_window.hpp's own remarks).
    // AGC Mode/Auto AGC/Notch-NR/AF are still the real, single
    // MainWindow-member controls (ReceiverPanel::BuildUiRx2 constructs
    // them but no longer adds them to its own form - see that method's
    // own remarks at each widget's construction site) - purely a "which
    // container lays it out" move. Step Atten is DIFFERENT: it's not a
    // per-receiver setting at all - Step Atten is a single hardware ADC
    // attenuator register shared by RX1/RX2 (both demodulate the same
    // wideband ADC stream), so there's no independent "_stepAttenuateEnabledCheck2"
    // to move here the way AGC Mode etc have. Added 2026-09-17 (user: "add
    // step atten to rx2 so it matches rx1 layout") as a genuine live
    // mirror instead - same bidirectional-sync technique as the top bar's
    // own Mic Gain mirror (main_window.cpp's own topBarMicGainSpin
    // remarks): two new widgets here, wired both directions to RX1's own
    // real _stepAttenuateEnabledCheck/_stepAttenuateValueSpin, plus
    // registered in _mainWindow's own _topBarEnabledMirrors map (with
    // installEventFilter on the real masters) so enabled/disabled state
    // tracks too, not just value. Toggling/adjusting either window's copy
    // moves the one real hardware register either way - not two
    // independent settings that could drift apart.
    auto* controlsRow2 = new QWidget(central);
    auto* controlsRow2Layout = new QHBoxLayout(controlsRow2);
    controlsRow2Layout->setContentsMargins(0, 0, 0, 0);
    controlsRow2Layout->setSpacing(8);
    auto* rxLabel = MakeRowsMoveHandle(
        QString::fromUtf8("\xE2\x98\xB0 RX2"), [this]() -> QWidget* { return _mainWindow->_spectrumStack2; },
        [this] { return _rowsOnSpectrumCheck && _rowsOnSpectrumCheck->isChecked(); },
        [this](bool on) { if (_rowsOnSpectrumCheck) _rowsOnSpectrumCheck->setChecked(on); }, controlsRow2);
    rxLabel->setObjectName("sectionLabel"); // same orange-accent style as "Receive (RX2)"/"Spectrum (RX2)" section headers
    // The title sits at the left of the window's top strip (user, 2026-11-27); dragging it still moves the button rows.
    if (auto* strip = titleBarWidget() ? qobject_cast<QHBoxLayout*>(titleBarWidget()->layout()) : nullptr) {
        rxLabel->setStyleSheet("background: transparent;");
        strip->insertWidget(0, rxLabel);
    } else {
        controlsRow2Layout->addWidget(rxLabel);
    }
    // Centered horizontally - see RX1's own identical 2026-09-28 remarks
    // (rx1_window.cpp) for why.
    controlsRow2Layout->addStretch(1);

    controlsRow2Layout->addWidget(new QLabel("AGC Mode:", controlsRow2));
    controlsRow2Layout->addWidget(_mainWindow->_agcModeCombo2);
    controlsRow2Layout->addSpacing(20);

    controlsRow2Layout->addWidget(new QLabel("Auto AGC:", controlsRow2));
    controlsRow2Layout->addWidget(_mainWindow->_autoAgcCheck2);
    _mainWindow->_autoAgcCheck2->setProperty("optionsMenuText", "Enable Auto AGC");   // "Enable" alone says nothing in a menu
    controlsRow2Layout->addWidget(_mainWindow->_autoAgcShiftSpin2);
    controlsRow2Layout->addWidget(_mainWindow->_autoAgcAttackMsSpin2);
    controlsRow2Layout->addSpacing(20);

    controlsRow2Layout->addWidget(new QLabel("Step Atten:", controlsRow2));
    auto* stepAttenEnabledMirror = new QCheckBox(controlsRow2);
    stepAttenEnabledMirror->setProperty("optionsMenuText", "Enable Step Atten");   // not its tooltip
    stepAttenEnabledMirror->setChecked(_mainWindow->_stepAttenuateEnabledCheck->isChecked());
    stepAttenEnabledMirror->setEnabled(_mainWindow->_stepAttenuateEnabledCheck->isEnabled());
    connect(stepAttenEnabledMirror, &QCheckBox::toggled, _mainWindow->_stepAttenuateEnabledCheck, &QCheckBox::setChecked);
    connect(_mainWindow->_stepAttenuateEnabledCheck, &QCheckBox::toggled, stepAttenEnabledMirror, &QCheckBox::setChecked);
    _mainWindow->_topBarEnabledMirrors[_mainWindow->_stepAttenuateEnabledCheck] = stepAttenEnabledMirror;
    _mainWindow->_stepAttenuateEnabledCheck->installEventFilter(_mainWindow);
    controlsRow2Layout->addWidget(stepAttenEnabledMirror);
    auto* stepAttenValueMirror = new QSpinBox(controlsRow2);
    stepAttenValueMirror->setRange(-28, 31); // matches _stepAttenuateValueSpin's own real range exactly
    stepAttenValueMirror->setSuffix(" dB");
    stepAttenValueMirror->setAccessibleName("Step Atten level");   // picks its tooltip
    stepAttenValueMirror->setValue(_mainWindow->_stepAttenuateValueSpin->value());
    stepAttenValueMirror->setEnabled(_mainWindow->_stepAttenuateValueSpin->isEnabled());
    connect(stepAttenValueMirror, &QSpinBox::valueChanged, _mainWindow->_stepAttenuateValueSpin, &QSpinBox::setValue);
    connect(_mainWindow->_stepAttenuateValueSpin, &QSpinBox::valueChanged, stepAttenValueMirror, &QSpinBox::setValue);
    _mainWindow->_topBarEnabledMirrors[_mainWindow->_stepAttenuateValueSpin] = stepAttenValueMirror;
    _mainWindow->_stepAttenuateValueSpin->installEventFilter(_mainWindow);
    controlsRow2Layout->addWidget(stepAttenValueMirror);
    controlsRow2Layout->addSpacing(20);

    // 2026-09-21: replaced by the MNF / +MNF / Auto buttons - see Rx1Window (NR Group dropdown stays).
    if (_mainWindow->_notchOverlay2) controlsRow2Layout->addWidget(_mainWindow->_notchOverlay2->TakeControlBar());
    controlsRow2Layout->addSpacing(12);

    // NR/NR2/SNB consolidated into one dropdown, 2026-09-18 (RX1's own
    // identical consolidation, Rx1Window::BuildUi, confirmed working - user:
    // "try this on rx1 first and if that works we can do the same for
    // rx2"). Only 3 checks here, not RX1's 5 - RX2 has no NB1/NB2 mirror at
    // all (_nb1Check/_nb2Check are RX1-only, permanently setEnabled(false)
    // placeholders - see ReceiverPanel::BuildUiRx1's own construction site -
    // so there's nothing to mirror). Real widgets (_noiseReductionCheck2/
    // _spectralNrCheck2/_snbCheck2) completely unchanged, same "which
    // container lays it out" move as everything else in this row.
    auto* nrDropdownButton2 = new QToolButton(controlsRow2);
    nrDropdownButton2->setObjectName("rowDropdown");   // shaded like the other buttons (theme.hpp)
    nrDropdownButton2->setToolTip("Noise reduction, noise blankers and the automatic notch. The number shows how many are on.");
    nrDropdownButton2->setPopupMode(QToolButton::InstantPopup);
    auto* nrMenu2 = new QMenu(nrDropdownButton2);
    if (_mainWindow->_notchFilterCheck2) _mainWindow->_notchFilterCheck2->setText("Notch (ANF)"); // the adaptive Notch lives in this dropdown now (user, 2026-09-21)
    const std::array<QCheckBox*, 8> nrChecks2 = {_mainWindow->_notchFilterCheck2, _mainWindow->_noiseReductionCheck2, _mainWindow->_spectralNrCheck2,
                                                  _mainWindow->_snbCheck2, _mainWindow->_nnrCheck2, // NNR (WDSP 2.10) added 2026-09-24
                                                  _mainWindow->_nr3Check2, _mainWindow->_dfnCheck2, _mainWindow->_nr4Check2};
    // Each checkbox wrapped in its own margined row widget, same overlap-
    // avoidance reasoning as RX1's own NR Group dropdown (user: "make sure
    // when the drop opens that the different tabs don not overlay on each
    // other").
    for (auto* check : nrChecks2) {
        auto* row = new QWidget(nrMenu2);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(6, 2, 6, 2);
        rowLayout->addWidget(check);
        auto* action = new QWidgetAction(nrMenu2);
        action->setDefaultWidget(row);
        nrMenu2->addAction(action);
    }
    nrMenu2->addSeparator();
    for (const auto kind : {MainWindow::AssistKind::Whistle, MainWindow::AssistKind::NoiseReduction}) { // not counted: they act by themselves
        auto* row = new QWidget(nrMenu2);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(6, 2, 6, 2);
        rowLayout->addWidget(_mainWindow->MakeAssistCheck(1, kind, row));
        auto* action = new QWidgetAction(nrMenu2);
        action->setDefaultWidget(row);
        nrMenu2->addAction(action);
    }
    nrDropdownButton2->setMenu(nrMenu2);
    nrMenu2->addAction("Effect meters...", _mainWindow, [mw = _mainWindow] { mw->ShowEffectMeters(); });
    auto updateNrDropdownLabel2 = [nrDropdownButton2, nrChecks2]() {
        int active = 0;
        for (auto* check : nrChecks2) {
            if (check->isChecked()) active++;
        }
        nrDropdownButton2->setText(QString("NR Group (%1) \xE2\x96\xBE").arg(active));
    };
    for (auto* check : nrChecks2) connect(check, &QCheckBox::toggled, nrDropdownButton2, updateNrDropdownLabel2);
    updateNrDropdownLabel2();
    controlsRow2Layout->addWidget(nrDropdownButton2);
    // Filter Width, then Tuning Step, sit between the NR Group and Squelch dropdowns (user, 2026-10-15; both used to be in the header row).
    controlsRow2Layout->addSpacing(12);
    controlsRow2Layout->addWidget(new QLabel("Filter Width:", controlsRow2));
    controlsRow2Layout->addWidget(_mainWindow->_rxFilterWidthSpin2);
    controlsRow2Layout->addWidget(_mainWindow->_rxFilterWidthPresetCombo2);
    controlsRow2Layout->addWidget(_mainWindow->_rxFilterFitButton2);
    _mainWindow->_rxFilterWidthPresetCombo2->setProperty("optionsMenuText", "Filter Width");
    controlsRow2Layout->addSpacing(12); // (Tuning Step now sits beside the AF slider in modeRow)

    // MNF / Notch list / Squelch (SSQL) / AM Squelch (AMSQ), moved here
    // 2026-09-18 (user: "if there is any of these controls still in rx2
    // can they be mirrored for rx2" - after RX1's own identical move,
    // Rx1Window::BuildUi) - real MainWindow-member widgets
    // (ReceiverPanel::BuildUiRx2 constructs them but no longer adds them
    // to its own form - see that method's own remarks at each widget's
    // construction site). Placed right after Notch/NR, same relative
    // position RX1's own move used.
    // 2026-09-21: MNF/Notch widgets no longer laid out here - see Rx1Window (NotchOverlay replaced them).

    // Squelch (SSQL) / AM Squelch (AMSQ) consolidated into one dropdown,
    // 2026-09-18 - RX1's own identical consolidation (Rx1Window::BuildUi)
    // confirmed working, now mirrored here (user: "try this on rx1 first
    // and if that works we can do the same for rx2"). Real widgets
    // (_squelchEnabledCheck2/_squelchThresholdSpin2/_amSquelchEnabledCheck2/
    // _amSquelchThresholdSpin2/_amSquelchMaxTailSpin2) completely unchanged -
    // each group's own label+controls row wrapped as one compound widget
    // inside its own QWidgetAction, with a separator between the two groups,
    // same margined-row overlap-avoidance as RX1's own dropdown.
    controlsRow2Layout->addSpacing(20);
    auto* squelchDropdownButton2 = new QToolButton(controlsRow2);
    squelchDropdownButton2->setObjectName("rowDropdown");   // shaded like the other buttons (theme.hpp)
    squelchDropdownButton2->setToolTip("Squelch silences the audio when no signal is there. The number shows how many are on.");
    squelchDropdownButton2->setPopupMode(QToolButton::InstantPopup);
    auto* squelchMenu2 = new QMenu(squelchDropdownButton2);

    auto* squelchRow2 = new QWidget(squelchMenu2);
    auto* squelchRowLayout2 = new QHBoxLayout(squelchRow2);
    squelchRowLayout2->setContentsMargins(6, 2, 6, 2);
    squelchRowLayout2->addWidget(new QLabel("Squelch:", squelchRow2));
    squelchRowLayout2->addWidget(_mainWindow->_squelchEnabledCheck2);
    squelchRowLayout2->addWidget(_mainWindow->_squelchThresholdSpin2);
    auto* squelchRowAction2 = new QWidgetAction(squelchMenu2);
    squelchRowAction2->setDefaultWidget(squelchRow2);
    squelchMenu2->addAction(squelchRowAction2);

    squelchMenu2->addSeparator();

    auto* amSquelchRow2 = new QWidget(squelchMenu2);
    auto* amSquelchRowLayout2 = new QHBoxLayout(amSquelchRow2);
    amSquelchRowLayout2->setContentsMargins(6, 2, 6, 2);
    amSquelchRowLayout2->addWidget(new QLabel("AM Squelch:", amSquelchRow2));
    amSquelchRowLayout2->addWidget(_mainWindow->_amSquelchEnabledCheck2);
    amSquelchRowLayout2->addWidget(_mainWindow->_amSquelchThresholdSpin2);
    amSquelchRowLayout2->addWidget(_mainWindow->_amSquelchMaxTailSpin2);
    auto* amSquelchRowAction2 = new QWidgetAction(squelchMenu2);
    amSquelchRowAction2->setDefaultWidget(amSquelchRow2);
    squelchMenu2->addAction(amSquelchRowAction2);

    squelchMenu2->addSeparator();
    auto* autoLevelRow2 = new QWidget(squelchMenu2);
    auto* autoLevelRowLayout2 = new QHBoxLayout(autoLevelRow2);
    autoLevelRowLayout2->setContentsMargins(6, 2, 6, 2);
    autoLevelRowLayout2->addWidget(_mainWindow->MakeAssistCheck(1, MainWindow::AssistKind::SquelchLevel, autoLevelRow2));
    auto* autoLevelRowAction2 = new QWidgetAction(squelchMenu2);
    autoLevelRowAction2->setDefaultWidget(autoLevelRow2);
    squelchMenu2->addAction(autoLevelRowAction2);

    squelchDropdownButton2->setMenu(squelchMenu2);
    auto updateSquelchDropdownLabel2 = [squelchDropdownButton2, mw = _mainWindow]() {
        int active = (mw->_squelchEnabledCheck2->isChecked() ? 1 : 0) + (mw->_amSquelchEnabledCheck2->isChecked() ? 1 : 0);
        squelchDropdownButton2->setText(QString("Squelch (%1) \xE2\x96\xBE").arg(active));
    };
    connect(_mainWindow->_squelchEnabledCheck2, &QCheckBox::toggled, squelchDropdownButton2, updateSquelchDropdownLabel2);
    connect(_mainWindow->_amSquelchEnabledCheck2, &QCheckBox::toggled, squelchDropdownButton2, updateSquelchDropdownLabel2);
    updateSquelchDropdownLabel2();
    controlsRow2Layout->addWidget(squelchDropdownButton2);

    // AF (RX2 volume), moved here 2026-09-17 (user: "move the af volume
    // for rx2 and place it on the far right side of the snb section") -
    // real MainWindow-member slider (ReceiverPanel::BuildUiRx2 constructs
    // it but no longer adds it to its own form - see that method's own
    // remarks at its construction site). addStretch(1) after it, not
    // before, so it sits at the far right of THIS row's own content
    // rather than being pushed off by the stretch. setMinimumWidth
    // matches the same real fix MainWindow's own top-bar _volumeSlider
    // needed (main_window.cpp, 2026-09-09) - a QSlider this compressed
    // can go undraggable.
    // (AF slider now lives beside the mode buttons - see modeRow above.)
    controlsRow2Layout->addStretch(1);
    outerLayout->addWidget(controlsRow2);
    _controlsRow = controlsRow2;

    // Receiver panel (_receiverPanel2, its scroll wrapper, and the
    // collapse/expand toggle) REMOVED entirely, 2026-09-18 - same "empty
    // container gets removed, not left as dead UI" treatment as RX1's own
    // identical removal just above (Rx1Window::BuildUi, see its own
    // remarks for the full reasoning) - ReceiverPanel::BuildUiRx2's own
    // rxForm ended up with every row moved out of it in this same pass
    // (MNF/Notch/Squelch/AM Squelch just above, plus AGC Mode/Auto AGC/
    // Step Atten/Notch-NR/AF from 2026-09-17), leaving nothing to show or
    // collapse. _receiverPanel2 itself is still constructed as always by
    // MainWindow::BuildUi - just never embedded in any visible layout now.
    // Real bug found+fixed 2026-09-18 - same missing hide() as RX1's own
    // _receiverPanel (Rx1Window::BuildUi, see its own remarks for the full
    // root cause): _receiverPanel2 is parented directly to MainWindow's
    // own `central` widget, so skipping receiverScroll->setWidget() alone
    // left it defaulting to visible at (0,0) on the MAIN window, not just
    // invisible within this one.
    _mainWindow->_receiverPanel2->hide();
    outerLayout->addWidget(_mainWindow->_spectrumGroup2, 1);

    setWidget(central);
    // Where the button group is: never shown itself, it holds the choice for the grip and for the spectrum's right-click menu.
    _rowsOnSpectrumCheck = new QCheckBox(this);
    _rowsOnSpectrumCheck->setObjectName("rowsOnSpectrumCheck");
    _rowsOnSpectrumCheck->hide();
    _rowsOnSpectrumCheck->setChecked(QSettings().value("gui/rx2ControlsOnSpectrum", true).toBool());
    connect(_rowsOnSpectrumCheck, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("gui/rx2ControlsOnSpectrum", on);
        ApplyControlsPlacement(on);
    });
    ApplyFrequencyReadoutPlacement(QSettings().value("gui/freqReadoutOnSpectrum", true).toBool());
    ApplyControlsPlacement(_rowsOnSpectrumCheck->isChecked());
    // Right-click anywhere on the receiver window where nothing else uses the click (the spectrum has its own, longer menu).
    EnableWindowOptionsMenu(this, {false, {}, {{"RX2 buttons on the spectrum", [this]() -> QWidget* { return _rowsOnSpectrumCheck; }},
        {"Frequency readout and signal meter on the spectrum", [this]() -> QWidget* {
             return _mainWindow->_settingsWindow ? _mainWindow->_settingsWindow->findChild<QCheckBox*>("freqOnSpectrumCheck") : nullptr; }},
        {"RX2 3D waterfall", [this]() -> QWidget* { return _mainWindow->_waterfall3DEnabledCheck2; }},
        {"Meter style", [this]() -> QWidget* { return _mainWindow->_meterStyleCombo; }}}, false, {}, {ReceiverLink(2), MeterLookLink()},
        [this](QMenu& menu) { AddWindowMenuItems(menu); }});
}

void Rx2Window::SyncModeButtonsFromCombo() {
    QComboBox* combo = _mainWindow->_rxModeCombo2;
    if (!combo || !_modeButtonGroup) return;
    if (QAbstractButton* button = _modeButtonGroup->button(combo->currentIndex())) {
        button->setChecked(true);
    }
    for (QAbstractButton* button : _modeButtonGroup->buttons()) {
        button->setEnabled(combo->isEnabled());
    }
}

void Rx2Window::SyncBandButtonsFromCombo() {
    QComboBox* combo = _mainWindow->_bandCombo2;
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

void Rx2Window::SetQuickButtonsHidden(bool bands, bool modes) {
    if (bands == _hideBands && modes == _hideModes) return;
    _hideBands = bands;
    _hideModes = modes;
    ApplyQuickButtonHiding();
}

// Both rows hold only buttons now (AF and Tuning Step moved to the main panel), so a HUD that shows them takes the whole row away.
void Rx2Window::ApplyQuickButtonHiding() {
    if (_bandRow && !_displayOnly) _bandRow->setVisible(!_hideBands);
    if (_modeRow && !_displayOnly) _modeRow->setVisible(!_hideModes);
}

void Rx2Window::SetDisplayOnly(bool on) {
    if (on == _displayOnly) return;
    _displayOnly = on;
    if (on) {
        QList<QWidget*> targets = {_bandRow, _modeRow, _controlsRow, _mainWindow->_zoomPanRow2};
        targets << _displayHideWidgets;
        if (titleBarWidget()) targets << titleBarWidget();
        for (QWidget* w : targets) {
            if (w && !w->isHidden()) {
                w->hide();
                _hiddenByDisplayMode << w;
            }
        }
        _spectrumGroupTitle = _mainWindow->_spectrumGroup2->title();
        _mainWindow->_spectrumGroup2->setTitle(QString());
    } else {
        for (const auto& w : _hiddenByDisplayMode) {
            if (w) w->show();
        }
        _hiddenByDisplayMode.clear();
        _mainWindow->_spectrumGroup2->setTitle(_spectrumGroupTitle);
        ApplyQuickButtonHiding();   // a HUD that shows the buttons still keeps the originals hidden
    }
}

} // namespace hl2::gui

namespace hl2::gui {

void Rx2Window::ApplyFrequencyReadoutPlacement(bool onSpectrum) {
    // The frequency readout AND the signal meter both move over the spectrum (user, 2026-10-15: saves header space).
    QWidget* centerGroup = _centerGroupLayout ? _centerGroupLayout->parentWidget() : nullptr;
    _readoutOnSpectrum = onSpectrum;
    if (onSpectrum) {
        PlaceVfoOnSpectrum(_mainWindow->_vfoDisplay2, _mainWindow->_spectrumGroup2, _mainWindow->_sMeterBar2, _mainWindow->_spectrumStack2);
        if (centerGroup) centerGroup->hide(); // nothing left in the header's centre group
    } else {
        ReleaseVfoFromSpectrum(_mainWindow->_vfoDisplay2, _mainWindow->_sMeterBar2);
        if (_centerGroupLayout) {
            _mainWindow->_vfoDisplay2->setParent(centerGroup);
            _mainWindow->_sMeterBar2->setParent(centerGroup);
            _centerGroupLayout->insertWidget(0, _mainWindow->_vfoDisplay2);
            _centerGroupLayout->insertWidget(1, _mainWindow->_sMeterBar2);
            _mainWindow->_vfoDisplay2->show();
            _mainWindow->_sMeterBar2->show();
            centerGroup->show();
        }
    }
    UpdateHeaderRowVisibility();
}

// The band / mode buttons and the AGC ... Squelch row, moved as one group: onto the spectrum below the readout, or above it in the
// header (user, 2026-11-26). The grip at the start of the second row, or the spectrum's right-click menu, moves it.
void Rx2Window::ApplyControlsPlacement(bool onSpectrum) {
    QWidget* headerGroup = _bandRow ? _bandRow->parentWidget() : nullptr;
    QWidget* centerGroup = _centerGroupLayout ? _centerGroupLayout->parentWidget() : nullptr;
    QWidget* headerRow = centerGroup ? centerGroup->parentWidget() : nullptr;
    QWidget* host = _mainWindow->_spectrumGroup2;
    if (!headerGroup || !headerRow || !_controlsRow || !host) return;
    // The header group is either on the spectrum's box or in the header row.
    const bool there = headerGroup->parentWidget() == host;
    if (onSpectrum && !there) {
        PlaceRowsOnSpectrum(host, _mainWindow->_spectrumStack2, {headerGroup, _controlsRow},
                            {_mainWindow->_vfoDisplay2, _mainWindow->_sMeterBar2});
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
void Rx2Window::UpdateHeaderRowVisibility() {
    QWidget* centerGroup = _centerGroupLayout ? _centerGroupLayout->parentWidget() : nullptr;
    QWidget* headerRow = centerGroup ? centerGroup->parentWidget() : nullptr;
    if (!headerRow) return;
    const bool rowsThere = _bandRow && _bandRow->parentWidget() && _bandRow->parentWidget()->parentWidget() == _mainWindow->_spectrumGroup2;
    headerRow->setVisible(!(_readoutOnSpectrum && rowsThere));
}

} // namespace hl2::gui
