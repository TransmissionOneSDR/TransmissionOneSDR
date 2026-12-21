#pragma once

#include <chrono>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <QImage>
#include <QPixmap>
#include <QPainterPath>
#include <QPoint>
#include <QWidget>

#include "hl2/dxcluster/spot_parser.hpp"
#include "hl2/logbook/qso_repository.hpp"

class QPaintEvent;
class QMouseEvent;
class QWheelEvent;
class QTimer;
class QMenu;

// Maps Phase 1 (2026-08-14) - Tab 1 ("Coverage"): a native, offline,
// zero-new-dependency worked-QSO world map. See live_map_widget.hpp for
// the separate Tab 2 ("Live") DX-cluster/propagation view. This widget
// draws its own simple equirectangular world projection in paintEvent
// (LonLatToPixel, hl2/logbook/map_projection.hpp, is the extracted/
// testable projection math - see tests/logbook/map_projection_tests.cpp),
// a real terrain/relief background (resources/world_terrain.png, see
// paintEvent's own remarks), falling back to flat coastlines
// (hl2/logbook/world_outline.hpp - see that header's own
// remarks) if the image asset can't be loaded, and plots one dot per
// distinct worked callsign
// with a resolvable DxccLookup::LookupLatLon position, plus a home-QTH
// marker read from the SAME stats/homeLat/stats/homeLon QSettings keys
// the operator sets in Settings > Display > Location and Chat > Home location - this widget only
// reads them (no marker is drawn until they are set).
namespace hl2::gui {

class DxClusterPanel;

class CoverageMapWidget : public QWidget {
    Q_OBJECT

public:
    explicit CoverageMapWidget(QWidget* parent = nullptr);

    /// repo: MapsWindow's own non-owning pointer, forwarded from
    /// LogbookWindow's own already-open QsoRepository - same ownership
    /// convention as every other panel/window in this app (StatsWindow,
    /// DxClusterPanel). Read-only ListQso calls only.
    void SetRepo(hl2::logbook::QsoRepository* repo);
    void SetLogKey(const std::string& logKey);

    /// Real per-band DX-spot filtering, 2026-09-10 (user: "have the
    /// spotting feature map the spots to the tuned band" - a step up from
    /// the coarse ham-vs-11m split SetLogKey's own `_logKey` already
    /// does). Empty string (the default) means "no extra narrowing beyond
    /// the existing ham/11m family split" - every ham-band spot still
    /// shows. A real band string ("20M", matching
    /// hl2::dxcluster::Spot::band's own format exactly - see
    /// RebuildDxSpots's own filter) narrows the SPOT layer down to just
    /// that band. Orthogonal to _logKey, which separately controls which
    /// repo/log the WORKED-QSO dots come from (see Refresh) - a tuned
    /// band has no bearing on which historical log you're looking at.
    void SetTunedBand(const std::string& band);

    /// Live DX spots + click-to-tune, 2026-08-28 (user: "add the function
    /// to show spots on the map along with the ability to click on a
    /// spot to tune"). Not owned - same LogbookWindow-owned instance
    /// MapsWindow already forwards to the Live tab. Connects to
    /// DxClusterPanel::SpotReceived (redraw on every new spot) and starts
    /// a 5s timer matching that panel's own prune cadence (see
    /// DxClusterPanel::CurrentSpots's own remarks) so spots that age out
    /// disappear from the map promptly even with no new spot arriving
    /// elsewhere to trigger a redraw.
    void SetDxClusterPanel(DxClusterPanel* panel);

    /// Re-runs ListQso against _repo for _logKey, rebuilds the per-call
    /// lat/lon cache and the plotted-point list, and repaints. Safe to
    /// call any time _repo is set (a null _repo just clears the map).
    void Refresh();

    /// Lat/lon graticule toggle, 2026-08-28 - the grid was removed by
    /// default (user: "remove the grid squares showing on the maps" -
    /// the terrain image alone gives enough visual reference), then
    /// brought back as an opt-in (user: "make the option to show the
    /// lat/lon graticule grid on the Coverage map") rather than deleting
    /// the drawing code outright. Off by default; MapsWindow persists the
    /// checkbox state via QSettings, same convention as this app's other
    /// display toggles.
    void SetShowGraticule(bool show);

    /// Greyline (day/night terminator) toggle, 2026-09-09 (user: "can we
    /// have a greyline for the coverage map") - see paintEvent's own
    /// remarks for the real rendering mechanism (a per-pixel day/night
    /// test via hl2::logbook::IsDaylight, not a traced polygon outline).
    /// Off by default, same "opt-in overlay" convention as
    /// SetShowGraticule above.
    void SetShowGreyline(bool show);

    /// 0 world map (the original), 1 reach rings (you in the middle, worked stations and live spots by bearing and distance, a click on a spot
    /// tunes to it), 2 spots by band (a bar per band, the farthest spot on each). Only the Maps window's map takes a look: the HUD map stays a map.
    void SetLook(int look);
    [[nodiscard]] int Look() const { return _look; }
    void AddLookMenu(QMenu& menu);
    /// A map that only shows what is live (the HUD's live map item): no worked-QSO log is needed, so it does not complain that none is set.
    void SetLiveOnly(bool on) { _liveOnly = on; update(); }
    /// No terrain picture behind the map: only the coastline outlines (drawn brighter), the grey line, home, spots and arc lines, on a see-through widget (the HUD's map).
    void SetTransparentBackground(bool on) {
        _transparentBackground = on;
        setAttribute(Qt::WA_TranslucentBackground, on);
        update();
    }
    /// Opacity of the night-side shading, 0.0-1.0 - user follow-up: "can
    /// the grey line have opacity like the coverage maps on the
    /// waterfall area" (i.e. an adjustable slider, same UX pattern as the
    /// Waterfall Overlay row's own terrain-opacity slider, main_window.cpp
    /// - a SEPARATE opacity value from that one, not shared, since they
    /// shade different things).
    void SetGreylineOpacity(double opacity);

signals:
    /// Emitted when the user clicks a live DX spot marker (NOT a worked-
    /// QSO dot - those are historical, nothing to tune to). freqKhz/mode
    /// match hl2::dxcluster::Spot's own fields exactly - MapsWindow does
    /// the actual MainWindow::TouchTuneToFrequencyMhz/TouchSetRxMode
    /// call, same "map widgets stay MainWindow-agnostic" boundary
    /// CoverageMapWidget already keeps for everything else.
    void SpotClicked(double freqKhz, const QString& mode);

protected:
    void paintEvent(QPaintEvent* event) override;
    void PaintBaseLayer(QPainter& painter, bool hasTerrain);
    int AnimationIntervalMs() const;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void leaveEvent(QEvent* event) override;
    bool event(QEvent* event) override;   // the window's help tip must not replace the hover readout of the world map

private:
    struct WorkedPoint {
        std::string call;
        std::string entityName;
        double lat = 0.0;
        double lon = 0.0;
    };

    struct DxSpotPoint {
        std::string call;
        std::string mode;
        double freqKhz = 0.0;
        double lat = 0.0;
        double lon = 0.0;
        /// Flag emoji + callsign, e.g. "🇩🇪 DL1ABC" - precomputed once in
        /// RebuildDxSpots (same DxccLookup::LookupCountry ->
        /// CountryNameToIso2 -> flag-emoji resolution the spectrum DX
        /// spot overlay already uses, main_window.cpp's own
        /// RefreshDxSpotOverlay) rather than re-resolved every paintEvent.
        QString label;
        /// When this spot was first seen (2026-08-28, user: "have new
        /// spots flash on the maps... a pulsing circle that enlarges and
        /// reduces") - carried forward across RebuildDxSpots calls for a
        /// spot that's still present (see that method's own remarks) so
        /// the pulse plays once per real spot arrival, not every 5s
        /// refresh tick.
        std::chrono::steady_clock::time_point firstSeenAt;
        /// Painting caches (filled by paintEvent): the label with its dark outline as one image, and the tracking line from home as a path in widget pixels.
        mutable QPixmap labelPixmap;
        mutable qreal labelPixmapDpr = 0.0;
        mutable QPainterPath trackPath;
        mutable bool trackPathValid = false;
    };

    /// Returns the index into _points whose plotted pixel position is
    /// within a small hit-radius of `pos`, or -1 if none - shared by
    /// mouseMoveEvent's own tooltip logic.
    [[nodiscard]] int HitTest(const QPoint& pos) const;
    /// Same hit-test shape as HitTest, against _dxSpotPoints instead -
    /// kept separate (not merged into one generic function) since the two
    /// point sets have different fields/behavior (worked dots show a
    /// tooltip only, spot markers are also clickable).
    [[nodiscard]] int HitTestDxSpot(const QPoint& pos) const;
    /// Re-reads DxClusterPanel::CurrentSpots(), resolves each spot's `dx`
    /// callsign to a lat/lon via the same DxccLookup::LookupLatLon this
    /// widget's own worked-QSO points already use, and repaints. Safe to
    /// call with _dxClusterPanel unset (just clears the spot layer).
    void RebuildDxSpots();

    /// Zoom/pan-aware projection helpers, 2026-08-28 (user: "have a zoom
    /// function added to the maps please") - every paintEvent/hit-test
    /// call site now routes through these instead of calling
    /// hl2::logbook::ToPixelZoomed(Unwrapped) directly with
    /// (_centerLon, _centerLat, _zoom, width(), height()) spelled out
    /// each time. Project: single points (dots/home/spots), wraps lon to
    /// the shortest-path delta from _centerLon first. ProjectUnwrapped:
    /// polygon points already run through UnwrapPolygonLongitudes (see
    /// that function's own remarks - re-wrapping per-point would corrupt
    /// an antimeridian-straddling coastline again). Unproject: inverse,
    /// used by wheelEvent (zoom-to-cursor) and mouseMoveEvent (drag-to-pan
    /// delta math).
    [[nodiscard]] std::pair<double, double> Project(double lon, double lat) const;
    [[nodiscard]] std::pair<double, double> ProjectUnwrapped(double lon, double lat) const;
    [[nodiscard]] std::pair<double, double> Unproject(double x, double y) const;
    /// Clamps _centerLon/_centerLat so the visible span at the current
    /// _zoom never extends past the world's own +/-180/+/-90 bounds -
    /// keeps the terrain-image source-rect crop in paintEvent always
    /// within the image, at the cost of not being able to pan the view
    /// across the antimeridian at high zoom (accepted v1 limitation, see
    /// this project's own memory notes on this feature).
    void ClampCenter();

    hl2::logbook::QsoRepository* _repo = nullptr; // not owned
    std::string _logKey = "ham";
    std::string _tunedBand; // empty = no extra narrowing beyond _logKey's own ham/11m split - see SetTunedBand's own remarks

    DxClusterPanel* _dxClusterPanel = nullptr; // not owned
    QTimer* _dxSpotRefreshTimer = nullptr;
    std::vector<DxSpotPoint> _dxSpotPoints;
    /// firstSeenAt per spot, keyed by "call|freqKhz" - survives across
    /// RebuildDxSpots calls (which otherwise rebuild _dxSpotPoints from
    /// scratch every time) so a spot's pulse animation timing is anchored
    /// to when it actually first arrived. Entries for spots no longer
    /// present are dropped each rebuild (see that method's own remarks).
    std::unordered_map<std::string, std::chrono::steady_clock::time_point> _spotFirstSeenAt;
    /// Drives repaints while any spot is within its pulse window - only
    /// running when needed (started in RebuildDxSpots, self-stops once
    /// nothing is still pulsing) rather than a permanent animation timer.
    QTimer* _pulseAnimTimer = nullptr;
    /// Great-circle tracking-line "marching ants" flow animation,
    /// 2026-09-05 - see kTrackingLineSegments's own header remarks
    /// (coverage_map_widget.cpp) for the full feature story. Started/
    /// stopped in RebuildDxSpots based on whether there's a home QTH AND
    /// at least one spot (both required for there to be any line to draw
    /// at all) - unlike _pulseAnimTimer, runs continuously rather than
    /// self-stopping after a fixed duration, since the lines themselves
    /// are permanent (as long as the spot is present), only their flow
    /// animation needs a running timer.
    QTimer* _trackingLineAnimTimer = nullptr;

    /// NASA Blue Marble terrain/bathymetry composite, loaded once in the
    /// constructor from resources/world_terrain.png (see paintEvent's own
    /// remarks) - isNull() if the asset couldn't be loaded, in which case
    /// paintEvent falls back to the flat WorldOutline polygon fill.
    QImage _terrainImage;

    std::vector<WorkedPoint> _points;
    /// Per-distinct-callsign LookupLatLon cache, cleared on every
    /// Refresh() - same "a log switch can change which lookup table
    /// applies to the same callsign string" reasoning as StatsWindow's
    /// own _latLonCache (stats_window.hpp:103-107).
    std::unordered_map<std::string, std::pair<double, double>> _latLonCache;

    int _look = 0;
    std::vector<std::pair<QRectF, int>> _spotHits;   // reach-rings look: rectangle -> index into _dxSpotPoints
    [[nodiscard]] bool AltLookActive() const { return _look != 0 && !_liveOnly && !_transparentBackground; }

    bool _hasHome = false;
    double _homeLat = 0.0;
    double _homeLon = 0.0;

    bool _showGraticule = false;
    bool _showGreyline = false;
    bool _liveOnly = false;
    bool _transparentBackground = false;
    double _greylineOpacity = 0.35; // matches live_map.html's own fillOpacity default

    /// Greyline night-mask cache, 2026-09-13 - performance fix. The pulse/
    /// tracking-line spot animations (both ticking once per
    /// screen frame, FrameIntervalMs) call update() continuously
    /// whenever any DX spot is on screen, which re-ran paintEvent's own
    /// per-block trig loop + a fresh QImage allocation ~60 times/sec even
    /// though the terminator itself only moves meaningfully over minutes.
    /// Cached now and only rebuilt every kGreylineRecomputeMs or on resize;
    /// opacity is applied at draw time (painter.setOpacity) instead of
    /// baked into the cached mask so the opacity slider doesn't need to
    /// invalidate it.
    // What the cached tracking-line paths were built for; any change drops them.
    QSize _trackKeySize;
    double _trackKeyZoom = 0.0;
    double _trackKeyLon = 0.0;
    double _trackKeyLat = 0.0;
    double _trackKeyHomeLat = 0.0;
    double _trackKeyHomeLon = 0.0;
    QPixmap _baseLayerCache;   // terrain crop + greyline + coastlines, redrawn only when a key below changes
    qreal _baseLayerDpr = 0.0;
    double _baseLayerZoom = 0.0;
    double _baseLayerLon = 0.0;
    double _baseLayerLat = 0.0;
    bool _baseLayerTransparent = false;
    bool _baseLayerHasTerrain = false;
    bool _baseLayerGreyline = false;
    double _baseLayerGreyOpacity = 0.0;
    qint64 _baseLayerGreyStamp = 0;
    QImage _greylineMaskCache;
    std::chrono::steady_clock::time_point _greylineMaskComputedAt{};

    /// Zoom/pan state, 2026-08-28 (user: "have a zoom function added to
    /// the maps please") - _zoom=1.0/_centerLon=0.0/_centerLat=0.0 is
    /// exactly the old fixed, unzoomed full-world view (matches
    /// LonLatToPixel's own formula, see ToPixelZoomed's own header
    /// remarks), so a freshly-opened Maps window looks identical to
    /// before this feature existed. Wheel zooms toward the cursor
    /// (wheelEvent); left-drag on empty map area pans (_isPanning tracks
    /// whether the current left-button-down originated on a spot marker,
    /// which takes the click-to-tune path instead - see mousePressEvent).
    double _zoom = 1.0;
    double _centerLon = 0.0;
    double _centerLat = 0.0;
    bool _isPanning = false;
    QPoint _panLastPos;
};

} // namespace hl2::gui
