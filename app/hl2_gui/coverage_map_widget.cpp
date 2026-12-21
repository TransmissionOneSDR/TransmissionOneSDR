#include "coverage_map_widget.hpp"
#include "look_preview.hpp"

#include "display_refresh.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <numbers>
#include <unordered_set>

#include <QActionGroup>
#include <QCoreApplication>
#include <QFontMetricsF>
#include <QMenu>
#include <QDir>
#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QTimer>
#include <QToolTip>
#include <QWheelEvent>

#include "coverage_looks.hpp"
#include "dx_cluster_panel.hpp"
#include "hl2/logbook/dxcc_lookup.hpp"
#include "hl2/logbook/geo_math.hpp"
#include "hl2/logbook/map_projection.hpp"
#include "hl2/logbook/world_outline.hpp"

using namespace hl2::logbook;

namespace hl2::gui {

namespace {
constexpr double kHitRadiusPx = 6.0;
constexpr double kDotRadiusPx = 3.5;
constexpr double kHomeRadiusPx = 6.0;
constexpr double kDxSpotRadiusPx = 5.5;
constexpr int kDxSpotRefreshMs = 5000; // matches DxClusterPanel's own prune-tick cadence

// Zoom, 2026-08-28 (user: "have a zoom function added to the maps
// please"). kMaxZoom=20 keeps the terrain-image source-rect crop
// (paintEvent) from shrinking below a few source pixels wide at this
// widget's typical on-screen size (1440x720 source image) - well past
// useful detail anyway since the embedded terrain asset has no more
// resolution to give past that.
constexpr double kMinZoom = 1.0;
constexpr double kMaxZoom = 20.0;
constexpr double kZoomStepFactor = 1.15; // per wheel notch (120 delta units)

// New-spot pulse animation, 2026-08-28 (user: "have new spots flash on
// the maps so they stand out better a pulsing circle that enlarges and
// reduces would be nice"). kPulseDurationMs: how long a spot keeps
// pulsing after it first arrives, then settles to the plain static ring.
// Repaint cadence while animating is one screen frame (FrameIntervalMs, 2026-11-02),
// without being a wasteful always-on timer (only runs
// while at least one spot is actually within its pulse window, see
// RebuildDxSpots's own remarks).
constexpr int kPulseDurationMs = 4000;
constexpr double kPulseCycleMs = 900.0; // one enlarge-then-reduce cycle
constexpr double kPulseMaxExtraRadiusPx = 9.0;

// Great-circle tracking lines, 2026-09-05 (user: "i would like the
// logbook maps to show a tracking line from my location to other spots
// shown on the maps", then "make the lines arc naturally with animated
// lines") - kTrackingLineSegments samples GreatCircleIntermediatePoint
// this many times per line; smooth enough to read as a curve at this
// widget's typical on-screen size without being an expensive polyline (a
// line is redrawn from scratch every paint while this animation runs,
// for every visible spot at once). The tracking line timer ticks at
// the pulse animation's own cadence (one screen frame) - the "marching ants" dash
// flow (see paintEvent's own remarks) needs to be smooth to read as
// motion rather than a jittery restep. Runs continuously (unlike the
// pulse, which self-stops after kPulseDurationMs) for as long as there's
// a home QTH AND at least one live spot to draw a line to - see
// RebuildDxSpots's own start/stop logic, same convention as
// _pulseAnimTimer's own.
constexpr int kTrackingLineSegments = 48;
constexpr double kTrackingLineDashLengthPx = 6.0;
constexpr double kTrackingLineGapLengthPx = 5.0;
constexpr double kTrackingLineFlowPxPerSec = 40.0; // dash pattern scroll speed

// Flag+callsign labels, 2026-08-28 (user: "show the callsign and a
// country flag on all live spots on the maps") - deliberately duplicated
// from main_window.cpp's own identical FlagEmojiFromIso2 (itself already
// a documented duplicate of DxClusterPanel-adjacent logic) - same "small,
// self-contained helper, independent copy over cross-class coupling"
// precedent this codebase already uses repeatedly (see
// MapSpotModeToRxMode's own 3 independent copies).
QString FlagEmojiFromIso2(const std::string& iso2) {
    if (iso2.size() != 2) return {};
    char a = static_cast<char>(std::toupper(static_cast<unsigned char>(iso2[0])));
    char b = static_cast<char>(std::toupper(static_cast<unsigned char>(iso2[1])));
    if (a < 'A' || a > 'Z' || b < 'A' || b > 'Z') return {};
    char32_t codepoints[2] = {
        static_cast<char32_t>(0x1F1E6 + (a - 'A')),
        static_cast<char32_t>(0x1F1E6 + (b - 'A')),
    };
    return QString::fromUcs4(codepoints, 2);
}
} // namespace

CoverageMapWidget::CoverageMapWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(360, 180);
    setMouseTracking(true);

    // Terrain background, 2026-08-28 - NASA Visible Earth "Blue Marble:
    // Next Generation w/ Topography and Bathymetry" (public domain, US
    // federal government work - not copyrighted), at its full native
    // 5400x2700 resolution and re-encoded as PNG (CMakeLists.txt's own
    // remarks on why PNG, not the smaller JPEG, was chosen - no imageformats
    // plugin dependency). Originally downsampled to 1440x720 (2026-08-28,
    // first cut of this widget) but re-generated at native resolution
    // the same day once the Coverage map got zoom (user: "when zooming in
    // on the world view map can we have higher resolution to match the
    // zoom levels") - the downsampled version was fine at the old fixed,
    // unzoomed view but went visibly blocky once zoom let the terrain
    // image's own source pixels get magnified. Same Greenwich-centered
    // equirectangular layout as
    // LonLatToPixel's own convention, confirmed visually before use, so
    // no reprojection is needed - it draws straight into this widget's
    // (0,0)-(w,h) rect. Source (regenerate procedure, same idea as
    // world_outline.hpp's own): NASA's Visible Earth "Blue Marble Next
    // Generation" topography/bathymetry series, e.g.
    // https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/base-topography-bathymetry/
    // (direct asset: eoimages.gsfc.nasa.gov's own
    // world.topo.bathy.200412.3x5400x2700.jpg, its largest single-file,
    // non-tiled resolution - the 21600x10800 version is split across 8
    // quadrant tiles, not worth the stitching complexity for this app)
    // - fetched via raw curl (not WebFetch, same reasoning as
    // world_outline.hpp - avoids any risk of an AI summarization pass
    // touching binary image data) then re-encoded to PNG with Pillow at
    // its native resolution, no downsample (see this constructor's own
    // remarks above on why the earlier 1440x720 downsample was reverted).
    QString terrainPath = QDir(QCoreApplication::applicationDirPath()).filePath("resources/world_terrain.png");
    _terrainImage.load(terrainPath);
    _look = std::clamp(QSettings().value("coverageMap/look", 0).toInt(), 0, 2);
    setToolTip("<qt>Worked stations and live DX spots. Right-click the window for Map look: the world map, reach rings (you in the middle, a click on a spot tunes to it) or spots by band.</qt>");
}

void CoverageMapWidget::SetRepo(QsoRepository* repo) {
    _repo = repo;
    Refresh();
}

void CoverageMapWidget::SetLogKey(const std::string& logKey) {
    _logKey = logKey;
    Refresh();
    RebuildDxSpots(); // re-applies the ham/11m spot band filter for the new log - see that method's own remarks
}

void CoverageMapWidget::SetTunedBand(const std::string& band) {
    _tunedBand = band;
    RebuildDxSpots();
}

void CoverageMapWidget::SetShowGraticule(bool show) {
    _showGraticule = show;
    update();
}

void CoverageMapWidget::SetShowGreyline(bool show) {
    _showGreyline = show;
    update();
}

void CoverageMapWidget::SetGreylineOpacity(double opacity) {
    _greylineOpacity = std::clamp(opacity, 0.0, 1.0);
    update();
}

void CoverageMapWidget::SetDxClusterPanel(DxClusterPanel* panel) {
    _dxClusterPanel = panel;
    if (_dxClusterPanel) {
        connect(_dxClusterPanel, &DxClusterPanel::SpotReceived, this, [this](const hl2::dxcluster::Spot&) { RebuildDxSpots(); });
        if (!_dxSpotRefreshTimer) {
            _dxSpotRefreshTimer = new QTimer(this);
            connect(_dxSpotRefreshTimer, &QTimer::timeout, this, &CoverageMapWidget::RebuildDxSpots);
        }
        _dxSpotRefreshTimer->start(kDxSpotRefreshMs);
    }
    RebuildDxSpots();
}

std::pair<double, double> CoverageMapWidget::Project(double lon, double lat) const {
    return ToPixelZoomed(lon, lat, width(), height(), _centerLon, _centerLat, _zoom);
}

std::pair<double, double> CoverageMapWidget::ProjectUnwrapped(double lon, double lat) const {
    return ToPixelZoomedUnwrapped(lon, lat, width(), height(), _centerLon, _centerLat, _zoom);
}

std::pair<double, double> CoverageMapWidget::Unproject(double x, double y) const {
    double lonSpan = 360.0 / _zoom;
    double latSpan = 180.0 / _zoom;
    double lon = NormalizeLon(_centerLon + (x - static_cast<double>(width()) / 2.0) / static_cast<double>(width()) * lonSpan);
    double lat = _centerLat - (y - static_cast<double>(height()) / 2.0) / static_cast<double>(height()) * latSpan;
    return {lon, lat};
}

void CoverageMapWidget::ClampCenter() {
    // At _zoom==1 both offsets collapse to 0 - the original always-
    // centered, unzoomed full-world view (see this widget's own header
    // remarks on _zoom's default matching LonLatToPixel exactly).
    double maxLonOffset = 180.0 - 180.0 / _zoom;
    double maxLatOffset = 90.0 - 90.0 / _zoom;
    _centerLon = std::clamp(_centerLon, -maxLonOffset, maxLonOffset);
    _centerLat = std::clamp(_centerLat, -maxLatOffset, maxLatOffset);
}

void CoverageMapWidget::RebuildDxSpots() {
    _dxSpotPoints.clear();
    // firstSeenAt tracking, 2026-08-28 - only entries for spots still
    // present survive into the new map (anything else has aged out of
    // DxClusterPanel::CurrentSpots() on its own, no separate pruning
    // logic needed here beyond "don't carry it forward").
    std::unordered_map<std::string, std::chrono::steady_clock::time_point> nextFirstSeenAt;
    auto now = std::chrono::steady_clock::now();
    bool anyStillPulsing = false;

    if (_dxClusterPanel) {
        bool isElevenM = (_logKey == "11m");
        for (const auto& spot : _dxClusterPanel->CurrentSpots()) {
            // Same band-scoping DxClusterPanel's own MaybeAlertNeeded/
            // MaybeAlertNewCall use (dx_cluster_panel.cpp) - CurrentSpots()
            // mixes every connected server's spots regardless of which
            // log is active (connections outlive a log switch, see that
            // panel's own SetActiveLog remarks), so this widget has to
            // filter to whichever band family matches _logKey itself,
            // otherwise switching to the 11m log would still show ham
            // spots mixed in on the map (user: "live spots for the 11m cb
            // band automaticly use the dx cluster server when using the
            // 11m cb band").
            bool spotIsElevenM = QString::fromStdString(spot.band).toUpper() == "11M";
            if (spotIsElevenM != isElevenM) continue;

            // Real per-band narrowing, 2026-09-10 - see SetTunedBand's
            // own remarks. Applied on top of the ham/11m family check
            // above, not instead of it (an empty _tunedBand still needs
            // that check to keep 11m spots off the ham map and vice
            // versa).
            if (!_tunedBand.empty() && QString::fromStdString(spot.band).toUpper() != QString::fromStdString(_tunedBand).toUpper()) continue;

            auto latLon = LookupLatLon(spot.dx, isElevenM ? std::optional<std::string>("11M") : std::nullopt);
            if (!latLon.has_value()) continue;

            // Flag + callsign label, 2026-08-28 - same
            // LookupCountry -> CountryNameToIso2 -> flag-emoji resolution
            // as the spectrum DX spot overlay (main_window.cpp's own
            // RefreshDxSpotOverlay) - falls back to plain callsign, no
            // flag, if the country/ISO2 lookup comes up empty.
            QString flag;
            std::optional<std::string> band = spot.band.empty() ? std::nullopt : std::optional<std::string>(spot.band);
            auto country = LookupCountry(spot.dx, band);
            if (country) {
                auto iso2 = CountryNameToIso2(*country);
                if (iso2) flag = FlagEmojiFromIso2(*iso2) + " ";
            }
            QString label = flag + QString::fromStdString(spot.dx);

            std::string key = spot.dx + "|" + std::to_string(spot.freqKhz);
            auto priorIt = _spotFirstSeenAt.find(key);
            auto firstSeenAt = priorIt != _spotFirstSeenAt.end() ? priorIt->second : now;
            nextFirstSeenAt[key] = firstSeenAt;
            if (now - firstSeenAt < std::chrono::milliseconds(kPulseDurationMs)) anyStillPulsing = true;

            _dxSpotPoints.push_back({spot.dx, spot.mode, spot.freqKhz, latLon->first, latLon->second, label, firstSeenAt});
        }
    }
    _spotFirstSeenAt = std::move(nextFirstSeenAt);

    if (anyStillPulsing) {
        if (!_pulseAnimTimer) {
            _pulseAnimTimer = new QTimer(this);
            // Self-stopping, 2026-08-28 - rather than waiting for the
            // next RebuildDxSpots call (up to kDxSpotRefreshMs=5s later)
            // to notice every spot's pulse window has elapsed, check on
            // every animation tick too so the ~60fps redraw stops
            // promptly once nothing is actually animating anymore.
            connect(_pulseAnimTimer, &QTimer::timeout, this, [this] {
                update();
                auto tickNow = std::chrono::steady_clock::now();
                bool stillPulsing = std::any_of(_dxSpotPoints.begin(), _dxSpotPoints.end(), [&](const DxSpotPoint& s) {
                    return tickNow - s.firstSeenAt < std::chrono::milliseconds(kPulseDurationMs);
                });
                if (!stillPulsing) _pulseAnimTimer->stop();
            });
        }
        if (!_pulseAnimTimer->isActive()) _pulseAnimTimer->start(AnimationIntervalMs());
    }

    // Tracking-line flow animation - see kTrackingLineSegments's own
    // header remarks for the full story. Runs continuously (not self-
    // stopping like the pulse timer above) for as long as there's
    // something to draw a line to/from; stopped outright once either
    // side of that is gone, rather than left spinning uselessly.
    if (_hasHome && !_dxSpotPoints.empty()) {
        if (!_trackingLineAnimTimer) {
            _trackingLineAnimTimer = new QTimer(this);
            connect(_trackingLineAnimTimer, &QTimer::timeout, this, [this] { update(); });
        }
        if (!_trackingLineAnimTimer->isActive()) _trackingLineAnimTimer->start(AnimationIntervalMs());
    } else if (_trackingLineAnimTimer) {
        _trackingLineAnimTimer->stop();
    }

    update();
}

void CoverageMapWidget::Refresh() {
    _points.clear();
    _latLonCache.clear();

    QSettings settings;
    _hasHome = settings.contains("stats/homeLat") && settings.contains("stats/homeLon");
    if (_hasHome) {
        _homeLat = settings.value("stats/homeLat").toDouble();
        _homeLon = settings.value("stats/homeLon").toDouble();
    }

    if (_repo) {
        bool isElevenM = (_logKey == "11m");
        std::unordered_set<std::string> seenCalls;

        auto rows = _repo->ListQso(_logKey, "", 100000);
        for (const auto& q : rows) {
            if (!seenCalls.insert(q.call).second) continue; // one dot per distinct callsign

            std::optional<std::pair<double, double>> latLon;
            auto cacheIt = _latLonCache.find(q.call);
            if (cacheIt != _latLonCache.end()) {
                latLon = cacheIt->second;
            } else {
                auto looked = LookupLatLon(q.call, isElevenM ? std::optional<std::string>("11M") : std::nullopt);
                if (looked.has_value()) {
                    _latLonCache[q.call] = *looked;
                    latLon = looked;
                }
            }
            if (!latLon.has_value()) continue;

            _points.push_back({q.call, q.dxccName.value_or("?"), latLon->first, latLon->second});
        }
    }

    update();
}

// A map on a HUD shares the window with the spectrum, so it animates at 30 frames a second at most; the full-size map follows the screen.
int CoverageMapWidget::AnimationIntervalMs() const {
    return _liveOnly ? std::max(33, FrameIntervalMs(this)) : FrameIntervalMs(this);
}

void CoverageMapWidget::PaintBaseLayer(QPainter& painter, bool hasTerrain) {
    if (hasTerrain) {
        // Real terrain/bathymetry background, 2026-08-28 - see this
        // widget's own constructor remarks for provenance. Cropped to the
        // currently zoomed/panned lon/lat span (source rect below) then
        // stretched to the full (0,0)-(w,h) rect, same independent
        // lon-over-width/lat-over-height scaling LonLatToPixel's own
        // formula uses at _zoom==1/_centerLon==_centerLat==0 (the image's
        // own lon/lat-to-pixel layout matches that projection exactly,
        // see this widget's own constructor remarks) - stays aligned with
        // the dots/graticule/coastline-outline below at any zoom/pan.
        double imgW = static_cast<double>(_terrainImage.width());
        double imgH = static_cast<double>(_terrainImage.height());
        double lonSpan = 360.0 / _zoom;
        double latSpan = 180.0 / _zoom;
        QRectF srcRect(
            imgW * (_centerLon - lonSpan / 2.0 + 180.0) / 360.0,
            imgH * (90.0 - (_centerLat + latSpan / 2.0)) / 180.0,
            imgW / _zoom,
            imgH / _zoom);
        if (!_transparentBackground) painter.drawImage(rect(), _terrainImage, srcRect);

        // Greyline (day/night terminator), 2026-09-09 (user: "can we have
        // a greyline for the coverage map"). Real per-pixel day/night
        // test (hl2::logbook::IsDaylight's own underlying elevation
        // formula, inlined here for the raw sine value rather than its
        // boolean result - see below) against each block's own Unproject-
        // derived lat/lon, NOT a traced terminator polygon - avoids the
        // antimeridian/pole-wrapping edge cases a polygon-ring approach
        // needs to handle correctly near the solstices (one pole is
        // entirely day or entirely night then). Sampled on a coarse
        // kGreylineBlockPx grid (this widget's own on-screen size is
        // small enough that per-pixel would be needless work) with a
        // small civil-twilight smoothstep band (elevation -6deg to 0deg)
        // for a soft dusk/dawn edge instead of the JS version's own hard
        // polygon boundary - a deliberate small enhancement, not a
        // behavior mismatch bug, since this is rendering-only and both
        // implementations agree on WHERE the terminator actually is.
        //
        // Cached, 2026-09-13 performance fix - this used to recompute
        // every single paint, which was fine when paintEvent only ran on
        // real state changes, but the pulse/tracking-line DX-spot
        // animations added later call update() continuously at ~60fps any
        // time a spot is on screen, which turned this into a per-frame
        // QImage allocation + trig-heavy nested loop running indefinitely
        // in the background. The terminator only moves meaningfully over
        // minutes (matches the JS Live Map tab's own 60s-interval version,
        // resources/live_map.html) so it's rebuilt at most every
        // kGreylineRecomputeMs, or immediately on resize since a stale-
        // sized cache would draw wrong. Opacity is applied via
        // painter.setOpacity() at draw time rather than baked into the
        // cached mask, so the opacity slider doesn't need to invalidate it.
        if (_showGreyline) {
            constexpr int kGreylineBlockPx = 4;
            constexpr double kRad = std::numbers::pi / 180.0;
            constexpr double kTwilightBandDeg = 6.0; // civil twilight width either side of the true terminator
            constexpr auto kGreylineRecomputeMs = std::chrono::milliseconds(30000);

            const auto nowSteady = std::chrono::steady_clock::now();
            const bool sizeStale = _greylineMaskCache.size() != size();
            const bool timeStale = nowSteady - _greylineMaskComputedAt >= kGreylineRecomputeMs;
            if (sizeStale || timeStale) {
                auto now = std::chrono::system_clock::now();
                double unixSecs = std::chrono::duration<double>(now.time_since_epoch()).count();
                auto [subLat, subLon] = SolarSubpoint(unixSecs);

                _greylineMaskCache = QImage(width(), height(), QImage::Format_ARGB32_Premultiplied);
                _greylineMaskCache.fill(Qt::transparent);
                {
                    QPainter maskPainter(&_greylineMaskCache);
                    for (int by = 0; by < height(); by += kGreylineBlockPx) {
                        for (int bx = 0; bx < width(); bx += kGreylineBlockPx) {
                            auto [lon, lat] = Unproject(bx + kGreylineBlockPx / 2.0, by + kGreylineBlockPx / 2.0);
                            double sinElevation = std::sin(lat * kRad) * std::sin(subLat * kRad) +
                                                  std::cos(lat * kRad) * std::cos(subLat * kRad) * std::cos((lon - subLon) * kRad);
                            double elevationDeg = std::asin(std::clamp(sinElevation, -1.0, 1.0)) / kRad;
                            // 1.0 = full night, 0.0 = full day, smooth in
                            // between across the twilight band.
                            double nightFactor = 1.0 - std::clamp((elevationDeg + kTwilightBandDeg) / kTwilightBandDeg, 0.0, 1.0);
                            if (nightFactor <= 0.0) continue;
                            QColor blockColor(0, 0, 0, static_cast<int>(255.0 * nightFactor));
                            maskPainter.fillRect(bx, by, kGreylineBlockPx, kGreylineBlockPx, blockColor);
                        }
                    }
                }
                _greylineMaskComputedAt = nowSteady;
            }
            painter.setOpacity(std::clamp(_greylineOpacity, 0.0, 1.0));
            painter.drawImage(0, 0, _greylineMaskCache);
            painter.setOpacity(1.0);
        }

        // Coastline OUTLINE only (no fill - the terrain image already
        // shows real coastlines far better than a flat fill could) drawn
        // on top for crispness, since the embedded image is downsampled
        // and can blur at this tab's typical on-screen size. Same
        // antimeridian-unwrap requirement as the fallback fill below.
        painter.setPen(_transparentBackground ? QPen(QColor(232, 244, 255, 210), 1.2) : QPen(QColor(255, 255, 255, 70), 0.75));   // the only land there is on a see-through map
        painter.setBrush(Qt::NoBrush);
        for (const auto& poly : WorldOutlinePolygons()) {
            if (poly.empty()) continue;
            std::vector<double> lons;
            lons.reserve(poly.size());
            for (const auto& pt : poly) lons.push_back(pt.lon);
            auto unwrappedLons = UnwrapPolygonLongitudes(lons, _centerLon);

            QPainterPath path;
            for (size_t i = 0; i < poly.size(); i++) {
                auto [x, y] = ProjectUnwrapped(unwrappedLons[i], poly[i].lat);
                if (i == 0) {
                    path.moveTo(x, y);
                } else {
                    path.lineTo(x, y);
                }
            }
            path.closeSubpath();
            painter.drawPath(path);
        }
    } else {
        // Fallback, 2026-08-28 - only reached if resources/world_terrain.png
        // couldn't be loaded (e.g. a dev build run outside its own build
        // tree, missing the POST_BUILD copy step). Same flat fill +
        // WorldOutline polygon fill this tab originally shipped with.
        painter.fillRect(rect(), QColor("#0a0e14"));

        // Real coastlines, 2026-08-28. Several
        // polygons (Russia/Alaska, Antarctica, Fiji) straddle the
        // antimeridian - UnwrapPolygonLongitudes prevents those from
        // stretching into a corrupted fill across the whole canvas (see
        // map_projection.hpp's own remarks - a real corruption bug seen in
        // practice before this was handled).
        painter.setPen(QPen(QColor("#233040"), 0.75));
        painter.setBrush(QColor("#141b24"));
        for (const auto& poly : WorldOutlinePolygons()) {
            if (poly.empty()) continue;

            std::vector<double> lons;
            lons.reserve(poly.size());
            for (const auto& pt : poly) lons.push_back(pt.lon);
            auto unwrappedLons = UnwrapPolygonLongitudes(lons, _centerLon);

            QPainterPath path;
            for (size_t i = 0; i < poly.size(); i++) {
                auto [x, y] = ProjectUnwrapped(unwrappedLons[i], poly[i].lat);
                if (i == 0) {
                    path.moveTo(x, y);
                } else {
                    path.lineTo(x, y);
                }
            }
            path.closeSubpath();
            painter.drawPath(path);
        }
    }
}

void CoverageMapWidget::SetLook(int look) {
    _look = std::clamp(look, 0, 2);
    QSettings().setValue("coverageMap/look", _look);
    update();
}

void CoverageMapWidget::AddLookMenu(QMenu& menu) {
    QMenu* sub = menu.addMenu("Map look");
    auto* group = new QActionGroup(sub);
    const char* names[] = {"World map", "Reach rings", "Spots by band"};
    for (int i = 0; i < 3; ++i) {
        QAction* a = sub->addAction(names[i], [this, i] { SetLook(i); });
        a->setCheckable(true);
        a->setChecked(i == _look);
        group->addAction(a);
    }
    AttachLookPreviews(sub, {LookSketch::MapWorld, LookSketch::MapRings, LookSketch::MapSpotsByBand});
}

void CoverageMapWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (AltLookActive()) {
        std::vector<CoverageWorked> worked;
        worked.reserve(_points.size());
        for (const WorkedPoint& wp : _points) worked.push_back({wp.lat, wp.lon});
        std::vector<CoverageSpot> spots;
        spots.reserve(_dxSpotPoints.size());
        for (const DxSpotPoint& s : _dxSpotPoints) spots.push_back({s.call, s.mode, s.freqKhz, s.lat, s.lon});
        _spotHits = PaintCoverageLook(painter, rect(), _look, _hasHome ? std::optional<std::pair<double, double>>(std::make_pair(_homeLat, _homeLon)) : std::nullopt, worked, spots);
        return;
    }

    const bool hasTerrain = !_terrainImage.isNull();

    // The terrain crop, greyline and coastlines only change with size, zoom, pan or the settings, so they are drawn into a pixmap once and blitted per
    // frame (the animations repaint at screen rate, which made this work run constantly and starved the spectrum when the map is on a HUD).
    {
        const qreal dpr = devicePixelRatioF();
        const qint64 greyStamp = _showGreyline ? static_cast<qint64>(_greylineMaskComputedAt.time_since_epoch().count()) : 0;
        const bool stale = _baseLayerCache.isNull() || _baseLayerCache.size() != size() * dpr || _baseLayerDpr != dpr || _baseLayerZoom != _zoom ||
                           _baseLayerLon != _centerLon || _baseLayerLat != _centerLat || _baseLayerTransparent != _transparentBackground ||
                           _baseLayerHasTerrain != hasTerrain || _baseLayerGreyline != _showGreyline || _baseLayerGreyOpacity != _greylineOpacity ||
                           (_showGreyline && std::chrono::steady_clock::now() - _greylineMaskComputedAt >= std::chrono::milliseconds(30000)) ||
                           _baseLayerGreyStamp != greyStamp;
        if (stale) {
            _baseLayerCache = QPixmap(size() * dpr);
            _baseLayerCache.setDevicePixelRatio(dpr);
            _baseLayerCache.fill(Qt::transparent);
            {
                QPainter basePainter(&_baseLayerCache);
                basePainter.setRenderHint(QPainter::Antialiasing, true);
                PaintBaseLayer(basePainter, hasTerrain);
            }
            _baseLayerDpr = dpr;
            _baseLayerZoom = _zoom;
            _baseLayerLon = _centerLon;
            _baseLayerLat = _centerLat;
            _baseLayerTransparent = _transparentBackground;
            _baseLayerHasTerrain = hasTerrain;
            _baseLayerGreyline = _showGreyline;
            _baseLayerGreyOpacity = _greylineOpacity;
            _baseLayerGreyStamp = _showGreyline ? static_cast<qint64>(_greylineMaskComputedAt.time_since_epoch().count()) : 0;
        }
        painter.drawPixmap(0, 0, _baseLayerCache);
    }

    // Lat/lon graticule every 30 degrees, opt-in (user: "make the option
    // to show the lat/lon graticule grid on the Coverage map" - see
    // SetShowGraticule's own remarks for why this went from always-on to
    // removed to opt-in). Semi-transparent white over the terrain image
    // (needs to read against both dark ocean and light land/ice), the
    // original flat dark-blue pens over the flat-fill fallback.
    if (_showGraticule) {
        QPen gridPen = hasTerrain ? QPen(QColor(255, 255, 255, 40), 1) : QPen(QColor("#1c2531"), 1);
        QPen accentPen = hasTerrain ? QPen(QColor(255, 255, 255, 90), 1) : QPen(QColor("#2a3644"), 1);
        painter.setPen(gridPen);
        for (int lon = -180; lon <= 180; lon += 30) {
            double x = ProjectUnwrapped(lon, 0).first; // x depends only on lon, not lat
            double yTop = ProjectUnwrapped(lon, 90).second;
            double yBottom = ProjectUnwrapped(lon, -90).second;
            painter.drawLine(QPointF(x, yTop), QPointF(x, yBottom));
        }
        for (int lat = -90; lat <= 90; lat += 30) {
            double y = ProjectUnwrapped(0, lat).second; // y depends only on lat, not lon
            double xLeft = ProjectUnwrapped(-180, lat).first;
            double xRight = ProjectUnwrapped(180, lat).first;
            painter.drawLine(QPointF(xLeft, y), QPointF(xRight, y));
        }
        // Equator/prime-meridian slightly brighter.
        painter.setPen(accentPen);
        double y = ProjectUnwrapped(0, 0).second;
        double xLeft = ProjectUnwrapped(-180, 0).first;
        double xRight = ProjectUnwrapped(180, 0).first;
        painter.drawLine(QPointF(xLeft, y), QPointF(xRight, y));
    }

    // Worked-entity dots.
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#3ad7d0"));
    for (const auto& p : _points) {
        auto [x, y] = Project(p.lon, p.lat);
        painter.drawEllipse(QPointF(x, y), kDotRadiusPx, kDotRadiusPx);
    }

    // Home QTH marker.
    if (_hasHome) {
        auto [x, y] = Project(_homeLon, _homeLat);
        painter.setBrush(QColor("#ffc93a"));
        painter.setPen(QPen(QColor("#0a0e14"), 2));
        painter.drawEllipse(QPointF(x, y), kHomeRadiusPx, kHomeRadiusPx);
    }

    // Great-circle tracking lines to every live spot, 2026-09-05 (user:
    // "i would like the logbook maps to show a tracking line from my
    // location to other spots shown on the maps", then "make the lines
    // arc naturally with animated lines") - sampled via
    // GreatCircleIntermediatePoint (hl2/logbook/geo_math.hpp) rather than
    // a straight pixel line, so a path spanning a real fraction of the
    // globe curves the way an equirectangular projection actually
    // represents a great circle, not a naive straight segment between two
    // projected points (which would cut across the map at the wrong
    // angle for anything but a very short hop). Longitudes unwrapped the
    // same way the coastline polygons above are (UnwrapPolygonLongitudes)
    // so a path crossing the antimeridian draws as one continuous curve
    // instead of snapping across the whole canvas. "Animated" via a
    // scrolling dash pattern (QPen::setDashOffset) - a flowing "current
    // direction" cue rather than a static line, driven by
    // _trackingLineAnimTimer (see that member's own header remarks,
    // coverage_map_widget.hpp, for why this timer runs continuously
    // rather than self-stopping like the pulse animation above it).
    auto paintNow = std::chrono::steady_clock::now(); // also used by the spot-pulse animation below
    if (_hasHome && !_dxSpotPoints.empty()) {
        double flowOffsetPx = std::fmod(
            std::chrono::duration<double>(paintNow.time_since_epoch()).count() * kTrackingLineFlowPxPerSec,
            kTrackingLineDashLengthPx + kTrackingLineGapLengthPx);
        // On a HUD (live-only) the lines are bolder and brighter: a small see-through map lost the thin 1.5 px, 60 percent ones.
        QPen linePen(_liveOnly ? QColor(255, 214, 90, 235) : QColor(255, 201, 58, 150), _liveOnly ? 2.5 : 1.5);
        linePen.setDashPattern({kTrackingLineDashLengthPx, kTrackingLineGapLengthPx});
        // Negative so the dashes appear to flow FROM home TOWARD the
        // spot (the path itself is built home-first below) rather than
        // the reverse - purely a visual direction choice, not physically
        // meaningful (SWR/propagation isn't actually directional here).
        linePen.setDashOffset(-flowOffsetPx);
        painter.setPen(linePen);
        painter.setBrush(Qt::NoBrush);
        // The paths only change with the view or home, so they are built once per view and reused every animation frame (only the dash offset moves).
        if (_trackKeySize != size() || _trackKeyZoom != _zoom || _trackKeyLon != _centerLon || _trackKeyLat != _centerLat || _trackKeyHomeLat != _homeLat ||
            _trackKeyHomeLon != _homeLon) {
            _trackKeySize = size();
            _trackKeyZoom = _zoom;
            _trackKeyLon = _centerLon;
            _trackKeyLat = _centerLat;
            _trackKeyHomeLat = _homeLat;
            _trackKeyHomeLon = _homeLon;
            for (const auto& s : _dxSpotPoints) s.trackPathValid = false;
        }
        for (const auto& s : _dxSpotPoints) {
            if (!s.trackPathValid) {
                std::vector<double> lons;
                std::vector<double> lats;
                lons.reserve(kTrackingLineSegments + 1);
                lats.reserve(kTrackingLineSegments + 1);
                for (int i = 0; i <= kTrackingLineSegments; i++) {
                    double f = static_cast<double>(i) / kTrackingLineSegments;
                    auto p = GreatCircleIntermediatePoint(_homeLat, _homeLon, s.lat, s.lon, f);
                    lats.push_back(p.lat);
                    lons.push_back(p.lon);
                }
                auto unwrappedLons = UnwrapPolygonLongitudes(lons, _centerLon);
                QPainterPath path;
                for (size_t i = 0; i < lats.size(); i++) {
                    auto [x, y] = ProjectUnwrapped(unwrappedLons[i], lats[i]);
                    if (i == 0) path.moveTo(x, y);
                    else path.lineTo(x, y);
                }
                s.trackPath = std::move(path);
                s.trackPathValid = true;
            }
            painter.drawPath(s.trackPath);
        }
    }

    // Live DX spots, 2026-08-28 - drawn last/on top (most time-sensitive
    // layer), a hollow ring rather than a filled dot so it reads as
    // distinct from the worked-QSO dots at a glance even before hovering.
    // Bright orange - doesn't collide with the cyan (worked)/amber (home)
    // palette already in use. Flag+callsign label drawn alongside each
    // ring (user: "show the callsign and a country flag on all live
    // spots on the maps") - a small dark backing rect keeps it readable
    // over the busy terrain image, same idea as the DBG header bar below.
    // "Segoe UI Emoji" explicitly, 2026-08-28 - the widget's own inherited
    // default font renders a flag's two regional-indicator codepoints as
    // separate fallback letter glyphs (e.g. literal "US") rather than a
    // merged flag pictograph on this machine - confirmed via screenshot,
    // not just assumed. Windows ships this font; DirectWrite (Qt6's
    // default Windows text backend) shapes the pair into a real flag
    // glyph when this specific font is requested.
    QFont spotFont("Segoe UI Emoji");
    spotFont.setPointSizeF(9.0);
    painter.setFont(spotFont);
    for (const auto& s : _dxSpotPoints) {
        auto [x, y] = Project(s.lon, s.lat);

        // New-spot pulse, 2026-08-28 (user: "have new spots flash on the
        // maps so they stand out better a pulsing circle that enlarges
        // and reduces would be nice") - a second, larger ring that
        // oscillates in radius (one enlarge-then-reduce cycle every
        // kPulseCycleMs) and fades out over kPulseDurationMs, drawn
        // BEHIND the plain static ring so the static ring always reads
        // clearly regardless of where the pulse currently is in its
        // cycle.
        auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(paintNow - s.firstSeenAt).count();
        if (ageMs < kPulseDurationMs) {
            double cyclePhase = std::fmod(static_cast<double>(ageMs), kPulseCycleMs) / kPulseCycleMs;
            double osc = std::abs(std::sin(cyclePhase * std::numbers::pi));
            double fadeOutT = 1.0 - static_cast<double>(ageMs) / kPulseDurationMs;
            double extraRadius = kPulseMaxExtraRadiusPx * osc * fadeOutT;
            int alpha = std::clamp(static_cast<int>(160 * fadeOutT), 0, 255);
            painter.setPen(QPen(QColor(255, 138, 61, alpha), 2));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(QPointF(x, y), kDxSpotRadiusPx + extraRadius, kDxSpotRadiusPx + extraRadius);
        }

        painter.setPen(QPen(QColor("#ff8a3d"), 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QPointF(x, y), kDxSpotRadiusPx, kDxSpotRadiusPx);

        // Outlined text, 2026-08-28 (user: "remove the black rectangle
        // that is showing with the spots, it is to hard to read") - a
        // dark 1px halo (drawn at 8 small offsets) behind the actual
        // color reads clearly over the busy, varying-brightness terrain
        // image without the blocky solid backing box this replaced.
        // The label and its halo are drawn into an image once per spot and device pixel ratio, then blitted (9 text draws a spot a frame was the cost).
        QPointF labelPos(x + kDxSpotRadiusPx + 3, y - kDxSpotRadiusPx - 2);
        const qreal dpr = devicePixelRatioF();
        const QFontMetricsF fm(spotFont);
        constexpr double kLabelMargin = 2.0;
        if (s.labelPixmap.isNull() || s.labelPixmapDpr != dpr) {
            const QSizeF textSize(fm.horizontalAdvance(s.label), fm.height());
            QPixmap pix(QSize(static_cast<int>(std::ceil((textSize.width() + 2 * kLabelMargin) * dpr)),
                              static_cast<int>(std::ceil((textSize.height() + 2 * kLabelMargin) * dpr))));
            pix.setDevicePixelRatio(dpr);
            pix.fill(Qt::transparent);
            {
                QPainter lp(&pix);
                lp.setRenderHint(QPainter::Antialiasing, true);
                lp.setFont(spotFont);
                const QPointF base(kLabelMargin, kLabelMargin + fm.ascent());
                lp.setPen(QColor(10, 14, 20, 230));
                for (int dx = -1; dx <= 1; dx++) {
                    for (int dy = -1; dy <= 1; dy++) {
                        if (dx == 0 && dy == 0) continue;
                        lp.drawText(base + QPointF(dx, dy), s.label);
                    }
                }
                lp.setPen(QColor("#ffcda3"));
                lp.drawText(base, s.label);
            }
            s.labelPixmap = std::move(pix);
            s.labelPixmapDpr = dpr;
        }
        painter.drawPixmap(labelPos - QPointF(kLabelMargin, kLabelMargin + fm.ascent()), s.labelPixmap);
    }

    if (!_repo && !_liveOnly) {
        painter.setPen(QColor("#6b7684"));
        painter.drawText(rect(), Qt::AlignCenter, "No repository set");
    }
}

int CoverageMapWidget::HitTest(const QPoint& pos) const {
    for (size_t i = 0; i < _points.size(); i++) {
        auto [x, y] = Project(_points[i].lon, _points[i].lat);
        double dx = x - pos.x();
        double dy = y - pos.y();
        if (std::sqrt(dx * dx + dy * dy) <= kHitRadiusPx) return static_cast<int>(i);
    }
    return -1;
}

int CoverageMapWidget::HitTestDxSpot(const QPoint& pos) const {
    for (size_t i = 0; i < _dxSpotPoints.size(); i++) {
        auto [x, y] = Project(_dxSpotPoints[i].lon, _dxSpotPoints[i].lat);
        double dx = x - pos.x();
        double dy = y - pos.y();
        if (std::sqrt(dx * dx + dy * dy) <= kHitRadiusPx) return static_cast<int>(i);
    }
    return -1;
}

void CoverageMapWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    if (AltLookActive()) {   // reach rings: a click on a spot tunes to it; nothing pans in the drawn looks
        for (const auto& [rect, index] : _spotHits) {
            if (!rect.contains(event->position())) continue;
            if (index < 0 || static_cast<size_t>(index) >= _dxSpotPoints.size()) return;   // the spots changed since the last paint
            const DxSpotPoint& s = _dxSpotPoints[static_cast<size_t>(index)];
            emit SpotClicked(s.freqKhz, QString::fromStdString(s.mode));
            return;
        }
        return;
    }
    int idx = HitTestDxSpot(event->pos());
    if (idx >= 0) {
        const DxSpotPoint& s = _dxSpotPoints[static_cast<size_t>(idx)];
        emit SpotClicked(s.freqKhz, QString::fromStdString(s.mode));
        return;
    }
    // Pan, 2026-08-28 (user: "have a zoom function added to the maps
    // please") - a left-press that doesn't land on a spot marker starts a
    // drag-to-pan (mouseMoveEvent below shifts _centerLon/_centerLat
    // while the button stays down). This map has no click-on-blank-area
    // behavior of its own, so a plain click with no movement in between
    // is a harmless no-op either way - safe to start pan-tracking
    // unconditionally here rather than requiring a movement threshold
    // first.
    _isPanning = true;
    _panLastPos = event->pos();
}

void CoverageMapWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) _isPanning = false;
}

void CoverageMapWidget::wheelEvent(QWheelEvent* event) {
    if (AltLookActive()) return;
    // Zoom-to-cursor, 2026-08-28 (user: "have a zoom function added to
    // the maps please") - the lon/lat currently under the cursor is
    // computed BEFORE changing _zoom, then _centerLon/_centerLat are
    // solved so that same lon/lat lands back under the cursor AFTER the
    // zoom change (standard "zoom toward what you're pointing at" map
    // behavior, not just zooming around the fixed view center).
    auto [cursorLon, cursorLat] = Unproject(event->position().x(), event->position().y());

    double notches = event->angleDelta().y() / 120.0; // 120 = one physical wheel notch on most mice
    double newZoom = std::clamp(_zoom * std::pow(kZoomStepFactor, notches), kMinZoom, kMaxZoom);
    if (newZoom == _zoom) {
        event->accept();
        return;
    }
    _zoom = newZoom;

    double lonSpan = 360.0 / _zoom;
    double latSpan = 180.0 / _zoom;
    _centerLon = NormalizeLon(
        cursorLon - (event->position().x() - static_cast<double>(width()) / 2.0) / static_cast<double>(width()) * lonSpan);
    _centerLat =
        cursorLat + (event->position().y() - static_cast<double>(height()) / 2.0) / static_cast<double>(height()) * latSpan;
    ClampCenter();
    update();
    event->accept();
}

void CoverageMapWidget::mouseMoveEvent(QMouseEvent* event) {
    if (AltLookActive()) return;
    // Drag-to-pan in progress, 2026-08-28 - see mousePressEvent's own
    // remarks. Takes priority over the tooltip logic below (panning and
    // hover-tooltips are mutually exclusive - a tooltip popping up mid-
    // drag would just be visual noise).
    if (_isPanning && (event->buttons() & Qt::LeftButton)) {
        QPoint delta = event->pos() - _panLastPos;
        _panLastPos = event->pos();
        double lonSpan = 360.0 / _zoom;
        double latSpan = 180.0 / _zoom;
        _centerLon -= delta.x() / static_cast<double>(width()) * lonSpan;
        _centerLat += delta.y() / static_cast<double>(height()) * latSpan;
        ClampCenter();
        QToolTip::hideText();
        update();
        return;
    }

    // Live DX spots take priority over worked dots when both are under
    // the cursor - they're the actionable (clickable) layer, and drawn
    // visually on top, so the tooltip should match what a click there
    // would actually do.
    int spotIdx = HitTestDxSpot(event->pos());
    if (spotIdx >= 0) {
        const DxSpotPoint& s = _dxSpotPoints[static_cast<size_t>(spotIdx)];
        QString text = QString::fromStdString(s.call) + QString(" — %1 kHz %2 (click to tune)")
                                                              .arg(s.freqKhz, 0, 'f', 1)
                                                              .arg(QString::fromStdString(s.mode));
        QToolTip::showText(event->globalPosition().toPoint(), text, this);
        return;
    }

    int idx = HitTest(event->pos());
    if (idx < 0) {
        QToolTip::hideText();
        return;
    }
    const WorkedPoint& p = _points[static_cast<size_t>(idx)];
    QString text = QString::fromStdString(p.call) + " (" + QString::fromStdString(p.entityName) + ")";
    if (_hasHome) {
        double km = HaversineKm(_homeLat, _homeLon, p.lat, p.lon);
        text += QString(" — %1 km").arg(qRound(km));
    }
    QToolTip::showText(event->globalPosition().toPoint(), text, this);
}

void CoverageMapWidget::leaveEvent(QEvent*) { QToolTip::hideText(); }

bool CoverageMapWidget::event(QEvent* event) {
    if (event->type() == QEvent::ToolTip && !AltLookActive()) return true;   // the world map shows its own readout for the point under the mouse
    return QWidget::event(event);
}

} // namespace hl2::gui
