#pragma once

#include <string>

#include <QMainWindow>

#include "hl2/logbook/qso_repository.hpp"

class QCheckBox;
class QCloseEvent;
class QPushButton;
class QSlider;
class QTabWidget;

// Maps Phase 1 (2026-08-14, the project plan) - the "Maps"
// window opened from LogbookWindow (same lazily-constructed/hide-not-
// close/geometry-persisted-via-QSettings pattern as StatsWindow - see
// that class's own header remarks for the template this one copies).
//
// Two tabs - "Coverage" (CoverageMapWidget, a native offline worked-QSO
// map) and "Globe" (Globe3DWidget, QOpenGLWidget) - plus a "Live Map"
// toolbar button that opens LiveMapWidget (a QWebEngineView-hosted
// Leaflet/OSM live DX-cluster spot map + propagation heatmap) in its OWN
// separate top-level window rather than a third tab (see BuildUi's own
// 2026-09-10 remarks - a real QOpenGLWidget/QWebEngineView same-window
// composition conflict, not a style choice). Live was originally deferred
// (2026-08-14) - the qtwebengine/qtwebchannel vcpkg dependency it needs
// hit a real MSVC build failure on this machine (the specific diagnosis
// was never fully settled - see this project's own 2026-08-14 follow-up
// notes questioning the original "path-length limit" theory). Re-attempted
// 2026-08-16 (user: "the maps in the logbook they had problems can you
// have a look" - the real problem: Coverage alone, with no real geography
// drawn (see CoverageMapWidget's own remarks), was the only tab that
// existed) under a `subst`-mapped short drive letter to rule out path-
// length as a factor either way. This wiring was written while that
// vcpkg build was still running in the background - if it's building
// clean and this comment is stale, update it; if the build failed, the
// qtwebengine/qtwebchannel vcpkg dependency (vcpkg.json) needs its own
// fresh diagnosis, don't assume the same fix applies twice.
namespace hl2::gui {

class MainWindow;
class DxClusterPanel;
class CoverageMapWidget;
class LiveMapWidget;
class Globe3DWidget;

class MapsWindow : public QMainWindow {
    Q_OBJECT

public:
    /// The application's accent colour changed: the live map's band-conditions overlay re-colours itself.
    void RefreshColours();

    /// mainWindow, repo: not owned, same conventions as StatsWindow's own
    /// constructor (repo is LogbookWindow's own already-open
    /// QsoRepository - read-only access only). dxClusterPanel: not owned,
    /// LogbookWindow's own existing DX Cluster panel instance - forwarded
    /// to the Coverage/Globe tabs' own SetDxClusterPanel (live spot
    /// markers + click-to-tune, 2026-08-28) and to the Live tab when
    /// built.
    explicit MapsWindow(
        MainWindow* mainWindow, hl2::logbook::QsoRepository* repo, DxClusterPanel* dxClusterPanel, QWidget* parent = nullptr);
    ~MapsWindow() override;

    MapsWindow(const MapsWindow&) = delete;
    MapsWindow& operator=(const MapsWindow&) = delete;

    /// Forwards to the Coverage AND Globe tabs' own SetLogKey+Refresh
    /// (both plot the same worked-QSO log, just in flat vs. 3D form).
    /// Live tab has no equivalent log-key concept (it plots live DX
    /// spots, not a stored log) - nothing to forward there.
    void SetLogKey(const std::string& logKey);
    void Refresh();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();
    /// Live DX spot click-to-tune, 2026-08-28 (user: "add the function to
    /// show spots on the map along with the ability to click on a spot
    /// to tune") - connected to both CoverageMapWidget::SpotClicked and
    /// Globe3DWidget::SpotClicked (identical signal shape on both, see
    /// each class's own remarks). Calls _mainWindow's own
    /// TouchTuneToFrequencyMhz/TouchSetRxMode pair directly, same real
    /// tuning path DxClusterPanel::TuneTo and the spectrum-overlay
    /// click-to-tune (main_window.cpp) both already use - keeps
    /// CoverageMapWidget/Globe3DWidget themselves MainWindow-agnostic.
    void OnMapSpotClicked(double freqKhz, const QString& mode);
#ifdef HL2_ENABLE_LIVE_MAP
    /// Lazily constructs _liveTab on first use - see this method's own
    /// definition (maps_window.cpp) for why eager construction, safe when
    /// this was just a hidden _tabs page, broke RX audio once it became a
    /// real top-level window.
    void EnsureLiveTab();
#endif

    MainWindow* _mainWindow; // not owned
    hl2::logbook::QsoRepository* _repo; // not owned
    DxClusterPanel* _dxClusterPanel; // not owned - now used, see BuildUi's own Live tab wiring

    QTabWidget* _tabs = nullptr;
    CoverageMapWidget* _coverageTab = nullptr;
    /// NOT a _tabs page (see BuildUi's own remarks) - constructed with
    /// Qt::Window so it gets its own separate top-level native window,
    /// opened via the toolbar's "Live Map" button instead of a tab. Still
    /// parented to `this` for lifetime/cleanup only.
    LiveMapWidget* _liveTab = nullptr;
    Globe3DWidget* _globeTab = nullptr;
    /// Lat/lon graticule toggle for the Coverage tab, 2026-08-28 - see
    /// CoverageMapWidget::SetShowGraticule's own remarks. Persisted via
    /// QSettings ("mapsWindow/showGraticule"), same convention as this
    /// app's other display-toggle checkboxes.
    QCheckBox* _showGraticuleCheck = nullptr;
    /// Globe idle auto-spin speed, 2026-08-28 (user: "give the globe
    /// rotation a slider to speed it up and slow it down") - Globe-only,
    /// same "lives in the shared toolbar regardless of active tab" choice
    /// as _showGraticuleCheck above. Persisted via QSettings
    /// ("mapsWindow/globeRotationSpeed").
    QSlider* _globeRotationSlider = nullptr;
};

} // namespace hl2::gui
