#include "maps_window.hpp"
#include "window_options_menu.hpp"
#include <QMenu>

#include <QCheckBox>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QTabWidget>
#include <QVBoxLayout>

#include "coverage_map_widget.hpp"
#include "globe_3d_widget.hpp"
#ifdef HL2_ENABLE_LIVE_MAP
#include "live_map_widget.hpp"
#endif
#include "main_window.hpp"
#include "theme.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

namespace {
constexpr float kGlobeMaxRotateDegPerTick = 0.4f; // 5x Globe3DWidget's own default speed, top of the slider's range

// Map-spot click-to-tune, 2026-08-28 - deliberately duplicated from
// DxClusterPanel's own identical, private MapSpotModeToRxMode
// (dx_cluster_panel.cpp) and main_window.cpp's own copy of the same
// mapping (see that file's own remarks) - same "small, self-contained
// helper, independent copy rather than a shared abstraction across
// genuinely separate call sites" precedent this codebase already uses
// (OpenGLSpectrumRenderer's own Peak Hold state, that class's own header
// remarks).
// (Superseded 2026-09-25: the mapping is now the single shared RxModeForSpot, radio_constants.hpp, reached via
// MainWindow::TouchSetRxModeForSpot.)
} // namespace

MapsWindow::MapsWindow(MainWindow* mainWindow, hl2::logbook::QsoRepository* repo, DxClusterPanel* dxClusterPanel, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow), _repo(repo), _dxClusterPanel(dxClusterPanel) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true, {}, {}, [this](QMenu& menu) { if (_coverageTab) _coverageTab->AddLookMenu(menu); }});   // right-click: this window's tick boxes and drop-downs, and the coverage map's look
    OfferHudInOptionsMenu(this, "map");
    BuildUi();

    QSettings settings;
    if (settings.contains("mapsWindow/geometry")) restoreGeometry(settings.value("mapsWindow/geometry").toByteArray());
    KeepOnAScreen(this); // 2026-11-22: stays on the screen it was on, see window_placement.hpp
}

MapsWindow::~MapsWindow() = default;

void MapsWindow::closeEvent(QCloseEvent* event) {
    QSettings settings;
    settings.setValue("mapsWindow/geometry", saveGeometry());
    // "shown" persisted in LogbookWindow::CloseOwnedWindows(), not here
    // (task_8f6a8f22, fixed 2026-09-09) - this closeEvent fires AFTER
    // CloseOwnedWindows() already hid this window during whole-app quit,
    // so capturing "shown" here would always read false.
    event->ignore();
    hide();
}

void MapsWindow::BuildUi() {
    setWindowTitle("Transmission One SDR Logbook Maps");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(1100, 760);

    auto* central = new QWidget(this);
    auto* rootLayout = new QVBoxLayout(central);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    // Graticule toggle row, 2026-08-28 (user: "make the option to show
    // the lat/lon graticule grid on the Coverage map" - see
    // CoverageMapWidget::SetShowGraticule's own remarks for the full
    // on-by-default -> removed -> opt-in story). Only affects the
    // Coverage tab (the Globe has no equivalent flat-grid concept), but
    // lives above the tab bar rather than inside that one tab so it
    // stays visible/reachable regardless of which tab is active.
    auto* toolbarRow = new QWidget(central);
    auto* toolbarLayout = new QHBoxLayout(toolbarRow);
    toolbarLayout->setContentsMargins(8, 6, 8, 6);
    _showGraticuleCheck = new QCheckBox("Show Grid", toolbarRow);
    QSettings settingsForGrid;
    bool showGraticule = settingsForGrid.value("mapsWindow/showGraticule", false).toBool();
    _showGraticuleCheck->setChecked(showGraticule);
    connect(_showGraticuleCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (_coverageTab) _coverageTab->SetShowGraticule(checked);
        QSettings settings;
        settings.setValue("mapsWindow/showGraticule", checked);
    });
    MoveToOptionsMenu(_showGraticuleCheck);

    // Globe idle auto-spin speed, 2026-08-28 (user: "give the globe
    // rotation a slider to speed it up and slow it down") - Globe-only,
    // same "lives in the shared toolbar regardless of active tab" choice
    // as the graticule checkbox above. 0 pauses the spin entirely; the
    // loaded value is applied again right after _globeTab is actually
    // constructed below, since it doesn't exist yet at this point.
    toolbarLayout->addWidget(new QLabel("Globe Rotation:", toolbarRow));
    _globeRotationSlider = new QSlider(Qt::Horizontal, toolbarRow);
    _globeRotationSlider->setRange(0, 100);
    _globeRotationSlider->setMaximumWidth(120);
    QSettings settingsForRotation;
    int rotationSliderValue = settingsForRotation.value("mapsWindow/globeRotationSpeed", 20).toInt();
    _globeRotationSlider->setValue(rotationSliderValue);
    connect(_globeRotationSlider, &QSlider::valueChanged, this, [this](int value) {
        if (_globeTab) _globeTab->SetAutoRotateSpeed(static_cast<float>(value) / 100.0f * kGlobeMaxRotateDegPerTick);
        QSettings settings;
        settings.setValue("mapsWindow/globeRotationSpeed", value);
    });
    toolbarLayout->addWidget(_globeRotationSlider);

    toolbarLayout->addStretch();
    toolbarLayout->addWidget(new QLabel("Right-click for options", toolbarRow));
    rootLayout->addWidget(toolbarRow);

    _tabs = new QTabWidget(central);
    rootLayout->addWidget(_tabs);

    _coverageTab = new CoverageMapWidget(_tabs);
    _coverageTab->SetShowGraticule(showGraticule);
    _coverageTab->SetRepo(_repo);
    _coverageTab->SetDxClusterPanel(_dxClusterPanel);
    connect(_coverageTab, &CoverageMapWidget::SpotClicked, this, &MapsWindow::OnMapSpotClicked);
    _tabs->addTab(_coverageTab, "Coverage");

    // Globe tab, 2026-08-28 (user: "can we have the maps with terrain and
    // also the 3d globe functions put into this app aswell") - see
    // globe_3d_widget.hpp's own remarks. No qtwebengine/HL2_ENABLE_LIVE_MAP
    // dependency at all (pure Qt6::OpenGLWidgets, already linked
    // unconditionally), so unlike the Live tab this one always builds.
    _globeTab = new Globe3DWidget(_tabs);
    _globeTab->SetRepo(_repo);
    _globeTab->SetDxClusterPanel(_dxClusterPanel);
    _globeTab->SetAutoRotateSpeed(static_cast<float>(rotationSliderValue) / 100.0f * kGlobeMaxRotateDegPerTick);
    connect(_globeTab, &Globe3DWidget::SpotClicked, this, &MapsWindow::OnMapSpotClicked);
    _tabs->addTab(_globeTab, "Globe");

    // Live map, 2026-08-16 - see this file's own header remarks for the
    // qtwebengine build history. SetRepo/SetDxClusterPanel match
    // LiveMapWidget's own documented constructor-adjacent setup calls
    // exactly (see that class's own header remarks) - repo for
    // SpotStatus::Evaluate's worked-before coloring, dxClusterPanel to
    // subscribe to its SpotReceived signal.
    //
    // HL2_ENABLE_LIVE_MAP guard, 2026-08-17 - the qtwebengine vcpkg build
    // this needs is a genuinely separate, multi-hour Chromium compile (see
    // CMakeLists.txt's own HL2_ENABLE_LIVE_MAP remarks) - this guard lets a
    // build directory without that dependency installed yet still build
    // every other unrelated feature (this one was added purely to unblock a
    // same-day RX audio fix's own build/test, not a change to this tab's
    // own design).
    //
    // A separate top-level window, NOT a _tabs page, since 2026-09-10 - a
    // real, live-verified Qt/Windows limitation, not a style choice: once a
    // QWebEngineView exists ANYWHERE in a top-level window's widget tree
    // (even on a currently-hidden tab), Qt negotiates D3D11 composition for
    // that ENTIRE window, and Globe3DWidget's QOpenGLWidget - this vcpkg Qt
    // build has no ANGLE support, so it can only render via desktop OpenGL
    // (WGL), not D3D11 - goes solid black (confirmed live: "The top-level
    // window is not using OpenGL for composition, 'D3D11' is not compatible
    // with QOpenGLWidget", plus initializeGL()/paintGL() never even firing,
    // reproduced on a completely fresh launch without ever touching this
    // tab, i.e. merely constructing+parenting the QWebEngineView was
    // enough). Qt::Window forces LiveMapWidget its own separate native
    // window (own HWND, own composition mode) while staying a `this`-owned
    // child for lifetime/cleanup - same fix shape as the RX audio/GPU-
    // compositing conflicts already documented in main.cpp, one level up:
    // isolate the GPU-conflicting surface instead of trying to make two
    // incompatible compositors share one window.
#ifdef HL2_ENABLE_LIVE_MAP
    // NOT constructed here - see EnsureLiveTab's own remarks (2026-09-10,
    // same day as the separate-top-level-window fix above) for why this
    // has to be lazy now, when it never needed to be before.
    auto* openLiveMapButton = new QPushButton("Live Map", toolbarRow);
    connect(openLiveMapButton, &QPushButton::clicked, this, [this]() {
        EnsureLiveTab();
        _liveTab->show();
        _liveTab->raise();
        _liveTab->activateWindow();
    });
    openLiveMapButton->setProperty("optionsMenuText", "Open the Live Map");
    MoveToOptionsMenu(openLiveMapButton);
#endif

    setCentralWidget(central);
}

#ifdef HL2_ENABLE_LIVE_MAP
void MapsWindow::EnsureLiveTab() {
    if (_liveTab) return;
    // Lazy, 2026-09-10 - real live-verified regression: eagerly
    // constructing LiveMapWidget in BuildUi() (as it was, harmlessly, back
    // when it was just a hidden _tabs page) was enough on its own to break
    // RX audio, even though the window itself was never shown. As a plain
    // QTabWidget page, Qt could defer the underlying QWebEngineView's own
    // native surface/renderer-process realization until the tab was first
    // actually selected; as a real top-level window (Qt::Window, needed for
    // the GL-composition fix just above), Qt appears to realize it right
    // away instead, which starts Chromium's own audio service - the exact
    // conflict main.cpp's own QTWEBENGINE_CHROMIUM_FLAGS remarks already
    // document for the RX1/RX2 weather widgets - well before the user ever
    // asked for a live map. Deferring construction to first click restores
    // the old "doesn't exist until you actually want it" behavior.
    _liveTab = new LiveMapWidget(this);
    _liveTab->setWindowFlags(Qt::Window); // own top-level HWND despite the `this` parent - see this member's own header remarks
    _liveTab->setWindowTitle("Transmission One SDR Live Map");   // the spot map; the propagation map is View > Propagation Map
    _liveTab->resize(1000, 700);
    _liveTab->SetRepo(_repo);
    _liveTab->SetDxClusterPanel(_dxClusterPanel);
}
#endif

void MapsWindow::SetLogKey(const std::string& logKey) {
    if (_coverageTab) _coverageTab->SetLogKey(logKey);
    if (_globeTab) _globeTab->SetLogKey(logKey);
}

void MapsWindow::Refresh() {
    if (_coverageTab) _coverageTab->Refresh();
    if (_globeTab) _globeTab->Refresh();
}

void MapsWindow::OnMapSpotClicked(double freqKhz, const QString& mode) {
    if (!_mainWindow) return;
    // Same real tuning path DxClusterPanel::TuneTo and the spectrum
    // overlay's own click-to-tune use (never a new mechanism, never
    // touches TX) - see this method's own header remarks.
    _mainWindow->TouchTuneToFrequencyMhz(freqKhz / 1000.0);
    _mainWindow->TouchSetRxModeForSpot(mode); // never pulls USB/LSB into a digital mode, see RxModeForSpot
    _mainWindow->AutoShowQslForSpotAtFreq(freqKhz);   // the logbook's Auto-show QSL card tick
}

} // namespace hl2::gui

namespace hl2::gui {
void MapsWindow::RefreshColours() {
#ifdef HL2_ENABLE_LIVE_MAP
    if (_liveTab) _liveTab->RefreshColours();
#endif
}
} // namespace hl2::gui
