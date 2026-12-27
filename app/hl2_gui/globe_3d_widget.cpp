#include "globe_3d_widget.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <unordered_set>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QMatrix4x4>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QPainter>
#include <QSettings>
#include <QHash>
#include <QImage>
#include <QTimer>
#include <QVector2D>
#include <QVector3D>
#include <QVector4D>
#include <QWheelEvent>
#include <QtMath>

#include "display_refresh.hpp"
#include "dx_cluster_panel.hpp"
#include "hl2/logbook/dxcc_lookup.hpp"
#include "hl2/logbook/geo_math.hpp"
#include "radio_constants.hpp"

using namespace hl2::logbook;

namespace hl2::gui {

namespace {
constexpr float kMarkerRadius = 1.006f; // just outside the sphere - avoids z-fighting with the terrain surface
// Map-pin markers, 2026-09-10 (user: "the pins used on the 3d globe are
// just round" then, after a real teardrop/balloon "location pin"
// reference model - see this class's own header remarks for the full
// story - "i tear drop style"). Supersedes this session's earlier
// pushpin (flat head + metal shaft) attempt: a teardrop pin is ONE
// continuous solid (see BuildPinLocalMesh's own remarks), not a
// separate head+shaft pair, so there's no shaft height/color to track
// here anymore - just each marker category's own pin HEIGHT (tip on the
// globe surface, in the same world units as kMarkerRadius) and the same
// established per-category colors this app has always used. Home keeps
// this app's existing size hierarchy (home > spots > worked dots).
// Sized down ~55%, 2026-09-10 (user: "tear drop is to large" - real live
// look was too big relative to the globe) - same relative hierarchy
// (home > spots > worked dots), just smaller absolute world-space
// heights.
constexpr float kPinHeightQso = 0.022f;
constexpr float kPinHeightDxSpot = 0.028f;
constexpr float kPinHeightHome = 0.038f;
// Label offset, 2026-09-10 - kept as its own named constant (was
// kDxSpotDotSize doing double duty as both the point-sprite's literal
// size AND this offset before today's teardrop-mesh rewrite; the mesh
// has no single "size" anymore, but the label still needs to sit just
// clear of the pin's on-screen footprint) - same numeric value as the
// old kDxSpotDotSize so label placement doesn't visibly shift.
constexpr float kDxSpotLabelOffsetPx = 14.0f;
// Tracking lines, 2026-09-09 - matches CoverageMapWidget's own
// kTrackingLineSegments (coverage_map_widget.cpp) so the sampled curve
// looks the same on both tabs.
constexpr int kGlobeTrackingLineSegments = 48;
constexpr int kDxSpotRefreshMs = 5000; // matches DxClusterPanel's own prune-tick cadence, see CoverageMapWidget's own remarks
constexpr float kDigitalSpotMaxAgeSecs = 20.0f * 60.0f; // a decoded station stays this long after it was last heard
constexpr float kSpotHitRadiusPx = 10.0f; // generous vs. the flat map's own 6px - point sprites are harder to land on precisely in 3D
constexpr float kClickMoveTolerancePx = 5.0f; // press-to-release movement below this counts as a click, not a drag

constexpr int kAutoRotateIntervalMs = 33; // ~30fps, matches this file's other paint-driving timers' granularity

// New-spot pulse animation, 2026-08-28 (user: "have new spots flash on
// the maps so they stand out better a pulsing circle that enlarges and
// reduces would be nice") - same design as CoverageMapWidget's own
// (kPulseDurationMs/kPulseCycleMs, see that file's remarks), values in
// seconds here since the marker vertex shader's own time uniform is.
// kNoPulseSentinel: QSO dots/home marker get this as their own
// spawnTime - always negative enough that `currentTime - spawnTime` can
// never fall under kPulseDurationSecs, so the shader's pulse branch never
// triggers for them.
constexpr float kPulseDurationSecs = 4.0f;
constexpr float kPulseCycleSecs = 0.9f;
constexpr float kPulseMaxExtraSize = 14.0f;
constexpr float kNoPulseSentinel = -1.0e6f;

/// Same lat/lon -> unit-sphere convention SetupSphereMesh's own vertex
/// generation uses (see that function's own remarks) - kept as one
/// shared helper so the mesh and every marker agree exactly on where
/// (lat, lon) lands, the same "one function, not duplicated per caller"
/// discipline hl2::logbook::LonLatToPixel gets in the flat Coverage tab.
// Flag+callsign labels, 2026-08-28 - deliberately duplicated (same
// precedent as CoverageMapWidget's own copy, see that file's remarks).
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

QVector3D LatLonToSpherePos(double latDeg, double lonDeg, float radius) {
    double latRad = qDegreesToRadians(latDeg);
    double lonRad = qDegreesToRadians(lonDeg);
    float x = static_cast<float>(radius * std::cos(latRad) * std::sin(lonRad));
    float y = static_cast<float>(radius * std::sin(latRad));
    float z = static_cast<float>(radius * std::cos(latRad) * std::cos(lonRad));
    return QVector3D(x, y, z);
}

// Teardrop/"map pin" mesh, 2026-09-10 - see BuildPinLocalMesh's own
// remarks for the full profile shape; these are LOCAL unit-space
// proportions (fraction of the pin's own total height), not world
// units - RebuildMarkerBuffer's own addPin lambda scales the whole
// built mesh by each marker's real kPinHeight* constant.
constexpr int kPinLonSegments = 14;
constexpr int kPinRingSteps = 16;
constexpr float kPinNeckY = 0.30f;      // where the spike ends and the bulb's shoulder begins
constexpr float kPinShoulderY = 0.42f;  // where the shoulder finishes easing into the dome
constexpr float kPinNeckRadiusFrac = 0.10f;
constexpr float kPinBulbRadiusFrac = 0.42f; // matches the reference model's roughly-0.4x-height bulb width

/// Radius of the teardrop-of-revolution profile at local height y in
/// [0,1] (0 = the tip touching the globe surface, 1 = the crown of the
/// dome) - three pieces: a needle-thin spike tapering OUT from the tip
/// (concave power curve, stays thin near the very point rather than
/// flaring immediately), a short eased "shoulder" that rounds the
/// transition into the bulb instead of leaving a hard step, then a
/// quarter-circle dome profile back down to r=0 at the crown - same
/// silhouette as the reference "location pin" 3D model (spike + rounded
/// balloon head), built from closed-form math instead of an imported
/// mesh since this app has no asset-import pipeline.
float TeardropProfileRadius(float y) {
    if (y <= 0.0f || y >= 1.0f) return 0.0f;
    if (y <= kPinNeckY) {
        float t = y / kPinNeckY;
        return kPinNeckRadiusFrac * std::pow(t, 1.5f);
    }
    if (y <= kPinShoulderY) {
        float t = (y - kPinNeckY) / (kPinShoulderY - kPinNeckY);
        float eased = t * t * (3.0f - 2.0f * t); // smoothstep
        return kPinNeckRadiusFrac + (kPinBulbRadiusFrac - kPinNeckRadiusFrac) * eased;
    }
    float t = (y - kPinShoulderY) / (1.0f - kPinShoulderY);
    return kPinBulbRadiusFrac * std::cos(t * static_cast<float>(M_PI) * 0.5f);
}

/// Builds one map-pin teardrop as a flat GL_TRIANGLES list (no index
/// buffer - same "CPU-transform a shared unit shape into one combined
/// world-space vertex buffer" convention RebuildMarkerBuffer already
/// uses for every other layer in this widget, see that function's own
/// addPin lambda for how each instance gets oriented/scaled/appended).
/// LOCAL space: tip at the origin, revolved around the local +Y axis,
/// crown of the dome at local y=1. Per-vertex position + an analytic
/// surface normal derived from the profile's own local tangent (central
/// difference against neighboring rings, standard surface-of-revolution
/// normal - see the derivation in this function's own ringNormal2D:
/// for a profile (r(y), y) revolved around Y, the outward normal is
/// proportional to (dy, -dr) in the (radial, y) plane). Regenerated
/// fresh on every call rather than cached - RebuildMarkerBuffer only
/// runs on a real data change (a QSO logged, a DX spot arriving), never
/// per-frame, so the cost is negligible.
void BuildPinLocalMesh(std::vector<QVector3D>& positions, std::vector<QVector3D>& normals) {
    std::vector<float> ys(kPinRingSteps + 1);
    std::vector<float> rs(kPinRingSteps + 1);
    for (int i = 0; i <= kPinRingSteps; i++) {
        ys[i] = static_cast<float>(i) / kPinRingSteps;
        rs[i] = TeardropProfileRadius(ys[i]);
    }

    auto ringPoint = [&](int ring, float angle) {
        float r = rs[ring];
        return QVector3D(r * std::cos(angle), ys[ring], r * std::sin(angle));
    };
    auto ringNormal2D = [&](int ring) {
        int prev = std::max(0, ring - 1);
        int next = std::min(kPinRingSteps, ring + 1);
        float dr = rs[next] - rs[prev];
        float dy = ys[next] - ys[prev];
        QVector2D n(dy, -dr);
        return n.isNull() ? QVector2D(1.0f, 0.0f) : n.normalized();
    };

    positions.clear();
    normals.clear();
    positions.reserve(static_cast<size_t>(kPinRingSteps) * kPinLonSegments * 6);
    normals.reserve(positions.capacity());

    for (int ring = 0; ring < kPinRingSteps; ring++) {
        QVector2D n0 = ringNormal2D(ring);
        QVector2D n1 = ringNormal2D(ring + 1);
        for (int lon = 0; lon < kPinLonSegments; lon++) {
            float a0 = 2.0f * static_cast<float>(M_PI) * lon / kPinLonSegments;
            float a1 = 2.0f * static_cast<float>(M_PI) * (lon + 1) / kPinLonSegments;

            QVector3D p00 = ringPoint(ring, a0);
            QVector3D p01 = ringPoint(ring, a1);
            QVector3D p10 = ringPoint(ring + 1, a0);
            QVector3D p11 = ringPoint(ring + 1, a1);

            QVector3D n00(n0.x() * std::cos(a0), n0.y(), n0.x() * std::sin(a0));
            QVector3D n01(n0.x() * std::cos(a1), n0.y(), n0.x() * std::sin(a1));
            QVector3D n10(n1.x() * std::cos(a0), n1.y(), n1.x() * std::sin(a0));
            QVector3D n11(n1.x() * std::cos(a1), n1.y(), n1.x() * std::sin(a1));

            positions.insert(positions.end(), {p00, p10, p01, p01, p10, p11});
            normals.insert(normals.end(), {n00, n10, n01, n01, n10, n11});
        }
    }
}

/// Orthonormal (right, forward) basis perpendicular to `up`, 2026-09-10 -
/// standard "build a frame from one vector" trick (pick a helper axis
/// not nearly parallel to `up`, cross twice) so BuildPinLocalMesh's own
/// local +Y axis can be rotated to point along each marker's own
/// outward-from-globe-center direction. The `up.y()` threshold check
/// just avoids the helper axis and `up` going near-parallel at the
/// globe's own poles, where a naive fixed helper would degenerate.
void OrthonormalBasisFromUp(const QVector3D& up, QVector3D& outRight, QVector3D& outForward) {
    QVector3D helper = (std::abs(up.y()) < 0.99f) ? QVector3D(0.0f, 1.0f, 0.0f) : QVector3D(1.0f, 0.0f, 0.0f);
    outRight = QVector3D::crossProduct(helper, up).normalized();
    outForward = QVector3D::crossProduct(up, outRight).normalized();
}
} // namespace

Globe3DWidget::Globe3DWidget(QWidget* parent) : QOpenGLWidget(parent) {
    setMinimumSize(360, 300);
    setMouseTracking(false); // orbit only needs move events while dragging - QWidget delivers those regardless of this flag
    _pulseClock.start();
    Instances().push_back(this);

    // Idle auto-spin - see _autoRotateTimer's own header remarks.
    _autoRotateTimer = new QTimer(this);
    // Ticks once per screen frame (120 fps on a 120 Hz monitor); the spin is by elapsed time so its speed stays what the
    // old 33 ms tick gave (the speed is "degrees per 33 ms").
    connect(_autoRotateTimer, &QTimer::timeout, this, [this, clock = QElapsedTimer()]() mutable {
        const double elapsedMs = clock.isValid() ? static_cast<double>(clock.restart()) : (clock.start(), static_cast<double>(kAutoRotateIntervalMs));
        if (_dragging) return; // don't fight the user's own rotation
        // With the spin off the globe must still be redrawn while there are lines, or their dashes stand still.
        if (_autoRotateDegPerTick == 0.0f) {
            if (_trackingLineVertexCount > 0) update();
            return;
        }
        _yaw += _autoRotateDegPerTick * static_cast<float>(std::min(elapsedMs, 100.0) / kAutoRotateIntervalMs);
        update();
    });
    _autoRotateTimer->start(FrameIntervalMsCapped());
}

Globe3DWidget::~Globe3DWidget() {
    std::erase(Instances(), this); // first: the early return below must not leave a dead globe in the list
    // Same context-lifecycle discipline as Waterfall3DWidget's own
    // destructor (see that class's own remarks on why the try/catch
    // guard matters - makeCurrent() can throw if the widget was never
    // actually shown).
    try {
        makeCurrent();
    } catch (...) {
        return;
    }
    delete _globeProgram;
    delete _terrainTexture;
    delete _nightTexture;
    delete _bumpTexture;
    delete _markerProgram;
    delete _trackingLineProgram;
    delete _starfieldProgram;
    if (_sphereBuffer.isCreated()) _sphereBuffer.destroy();
    if (_sphereIndexBuffer.isCreated()) _sphereIndexBuffer.destroy();
    if (_sphereVAO.isCreated()) _sphereVAO.destroy();
    if (_markerBuffer.isCreated()) _markerBuffer.destroy();
    if (_markerVAO.isCreated()) _markerVAO.destroy();
    if (_trackingLineBuffer.isCreated()) _trackingLineBuffer.destroy();
    if (_trackingLineVAO.isCreated()) _trackingLineVAO.destroy();
    if (_starfieldBuffer.isCreated()) _starfieldBuffer.destroy();
    if (_starfieldVAO.isCreated()) _starfieldVAO.destroy();
    doneCurrent();
}

void Globe3DWidget::SetRepo(QsoRepository* repo) {
    _repo = repo;
    Refresh();
}

void Globe3DWidget::SetLogKey(const std::string& logKey) {
    _logKey = logKey;
    Refresh();
    RebuildDxSpots(); // re-applies the ham/11m spot band filter for the new log - see that method's own remarks
}

void Globe3DWidget::Refresh() {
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

    if (_glReady) {
        // Real GL context needed here (audit finding 2026-08-29 - see
        // RebuildMarkerBuffer's own remarks) - this is a plain Qt slot,
        // not a GL callback, so the context isn't current on entry the
        // way it is inside initializeGL()/paintGL().
        try {
            makeCurrent();
            RebuildMarkerBuffer();
            doneCurrent();
        } catch (...) {
        }
    } else {
        _markersDirty = true; // picked up by paintGL once the context exists
    }
    update();
}

void Globe3DWidget::SetTunedBand(const std::string& band) {
    _tunedBand = band;
    RebuildDxSpots();
}

void Globe3DWidget::SetDxClusterPanel(DxClusterPanel* panel) {
    _dxClusterPanel = panel;
    if (_dxClusterPanel) {
        connect(_dxClusterPanel, &DxClusterPanel::SpotReceived, this, [this](const hl2::dxcluster::Spot&) { RebuildDxSpots(); });
        if (!_dxSpotRefreshTimer) {
            _dxSpotRefreshTimer = new QTimer(this);
            connect(_dxSpotRefreshTimer, &QTimer::timeout, this, &Globe3DWidget::RebuildDxSpots);
        }
        _dxSpotRefreshTimer->start(kDxSpotRefreshMs);
    }
    RebuildDxSpots();
}

std::vector<Globe3DWidget::DigitalSpot>& Globe3DWidget::DigitalSpots() {
    static std::vector<DigitalSpot> spots;
    return spots;
}

std::vector<Globe3DWidget*>& Globe3DWidget::Instances() {
    static std::vector<Globe3DWidget*> globes;
    return globes;
}

float Globe3DWidget::DigitalClockSecs() {
    static const QElapsedTimer clock = [] {
        QElapsedTimer t;
        t.start();
        return t;
    }();
    return static_cast<float>(clock.elapsed()) / 1000.0f;
}

void Globe3DWidget::PruneDigitalSpots() {
    const float now = DigitalClockSecs();
    std::erase_if(DigitalSpots(), [now](const DigitalSpot& s) { return now - s.lastHeardSecs > kDigitalSpotMaxAgeSecs; });
}

void Globe3DWidget::AddDigitalSpot(const QString& call, const QString& locator, const QString& mode) {
    const auto latLon = MaidenheadToLatLon(locator);
    if (!latLon.has_value()) return; // a signal report such as "-10", not a grid

    PruneDigitalSpots();
    const float now = DigitalClockSecs();
    auto& spots = DigitalSpots();
    auto it = std::find_if(spots.begin(), spots.end(), [&](const DigitalSpot& s) { return s.call == call && s.mode == mode; });
    // A station heard again keeps its one pin and does not pulse again.
    if (it == spots.end()) spots.push_back({call, mode, latLon->first, latLon->second, now, now});
    else *it = {call, mode, latLon->first, latLon->second, it->firstHeardSecs, now};

    for (Globe3DWidget* globe : Instances()) {
        globe->_markersDirty = true; // rebuilt in paintGL, where the GL context is current
        globe->EnsurePulseAnimRunning();
        globe->update();
    }
}

void Globe3DWidget::EnsurePulseAnimRunning() {
    if (!_pulseAnimTimer) {
        _pulseAnimTimer = new QTimer(this);
        // Self-stopping - see CoverageMapWidget's own identical
        // _pulseAnimTimer remarks for why (avoids waiting up to
        // kDxSpotRefreshMs for the next RebuildDxSpots to notice
        // nothing is animating anymore).
        connect(_pulseAnimTimer, &QTimer::timeout, this, [this] {
            update();
            const float nowSecs = static_cast<float>(_pulseClock.elapsed()) / 1000.0f;
            const float digitalNow = DigitalClockSecs();
            const bool stillPulsing =
                std::any_of(_dxSpotPoints.begin(), _dxSpotPoints.end(),
                            [&](const DxSpotPoint& s) { return nowSecs - s.spawnTimeSecs < kPulseDurationSecs; }) ||
                std::any_of(DigitalSpots().begin(), DigitalSpots().end(),
                            [&](const DigitalSpot& s) { return digitalNow - s.firstHeardSecs < kPulseDurationSecs; });
            if (!stillPulsing) _pulseAnimTimer->stop();
        });
    }
    if (!_pulseAnimTimer->isActive()) _pulseAnimTimer->start(FrameIntervalMsCapped());
}

void Globe3DWidget::RebuildDxSpots() {
    _dxSpotPoints.clear();
    std::unordered_map<std::string, float> nextFirstSeenAt;
    float nowSecs = static_cast<float>(_pulseClock.elapsed()) / 1000.0f;
    bool anyStillPulsing = false;

    if (_dxClusterPanel) {
        bool isElevenM = (_logKey == "11m");
        for (const auto& spot : _dxClusterPanel->CurrentSpots()) {
            // Same band-scoping as CoverageMapWidget::RebuildDxSpots - see
            // that method's own remarks (user: "live spots for the 11m cb
            // band automaticly use the dx cluster server when using the
            // 11m cb band").
            bool spotIsElevenM = QString::fromStdString(spot.band).toUpper() == "11M";
            if (spotIsElevenM != isElevenM) continue;

            // Real per-band narrowing, 2026-09-10 - see SetTunedBand's
            // own remarks.
            if (!_tunedBand.empty() && QString::fromStdString(spot.band).toUpper() != QString::fromStdString(_tunedBand).toUpper()) continue;

            auto latLon = LookupLatLon(spot.dx, isElevenM ? std::optional<std::string>("11M") : std::nullopt);
            if (!latLon.has_value()) continue;

            // Flag + callsign label, 2026-08-28 - same
            // LookupCountry -> CountryNameToIso2 -> flag-emoji resolution
            // as CoverageMapWidget::RebuildDxSpots (see that method's own
            // remarks) and the spectrum DX spot overlay.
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
            float spawnTimeSecs = priorIt != _spotFirstSeenAt.end() ? priorIt->second : nowSecs;
            nextFirstSeenAt[key] = spawnTimeSecs;
            if (nowSecs - spawnTimeSecs < kPulseDurationSecs) anyStillPulsing = true;

            _dxSpotPoints.push_back({spot.dx, spot.mode, spot.freqKhz, latLon->first, latLon->second, label, spawnTimeSecs, flag});
        }
    }
    _spotFirstSeenAt = std::move(nextFirstSeenAt);

    PruneDigitalSpots();
    if (anyStillPulsing) EnsurePulseAnimRunning();

    if (_glReady) {
        // Same real makeCurrent()/doneCurrent() need as Refresh() above -
        // RebuildDxSpots is a plain Qt slot too.
        try {
            makeCurrent();
            RebuildMarkerBuffer();
            doneCurrent();
        } catch (...) {
        }
    } else {
        _markersDirty = true;
    }
    update();
}

void Globe3DWidget::initializeGL() {
    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();
    f->glClearColor(0.02f, 0.0f, 0.05f, 1.0f); // same deep-space-purple as Waterfall3DWidget's own clearColor
    f->glEnable(GL_DEPTH_TEST);

    CompileShaders();
    SetupSphereMesh();

    // Terrain texture - the SAME resources/world_terrain.png file
    // CoverageMapWidget already loads (see that class's own constructor
    // remarks for full provenance) - no separate asset, no extra
    // download/licensing note needed. Upload the image as it is: its first
    // row (north) lands at v=0, which is the north pole in SetupSphereMesh.
    // Flipping it draws the earth upside down under correctly placed spots.
    QString terrainPath = QDir(QCoreApplication::applicationDirPath()).filePath("resources/world_terrain.png");
    QImage terrainImage(terrainPath);
    if (!terrainImage.isNull()) {
        _terrainTexture = new QOpenGLTexture(terrainImage);
        _terrainTexture->setMinificationFilter(QOpenGLTexture::LinearMipMapLinear);
        _terrainTexture->setMagnificationFilter(QOpenGLTexture::Linear);
        _terrainTexture->setWrapMode(QOpenGLTexture::DirectionS, QOpenGLTexture::Repeat); // seamless at the antimeridian seam
        _terrainTexture->setWrapMode(QOpenGLTexture::DirectionT, QOpenGLTexture::ClampToEdge);
    }

    // Night-lights + bump textures, 2026-09-10 - same loading convention
    // as _terrainTexture just above (same no-flip/wrap-mode reasoning,
    // same UV convention so all three line up on the sphere with zero
    // extra math). See this class's own header remarks (_nightTexture)
    // for where these came from.
    QString nightPath = QDir(QCoreApplication::applicationDirPath()).filePath("resources/world_night_lights.png");
    QImage nightImage(nightPath);
    if (!nightImage.isNull()) {
        _nightTexture = new QOpenGLTexture(nightImage);
        _nightTexture->setMinificationFilter(QOpenGLTexture::LinearMipMapLinear);
        _nightTexture->setMagnificationFilter(QOpenGLTexture::Linear);
        _nightTexture->setWrapMode(QOpenGLTexture::DirectionS, QOpenGLTexture::Repeat);
        _nightTexture->setWrapMode(QOpenGLTexture::DirectionT, QOpenGLTexture::ClampToEdge);
    }
    QString bumpPath = QDir(QCoreApplication::applicationDirPath()).filePath("resources/world_terrain_bump.png");
    QImage bumpImage(bumpPath);
    if (!bumpImage.isNull()) {
        _bumpTexture = new QOpenGLTexture(bumpImage);
        _bumpTexture->setMinificationFilter(QOpenGLTexture::LinearMipMapLinear);
        _bumpTexture->setMagnificationFilter(QOpenGLTexture::Linear);
        _bumpTexture->setWrapMode(QOpenGLTexture::DirectionS, QOpenGLTexture::Repeat);
        _bumpTexture->setWrapMode(QOpenGLTexture::DirectionT, QOpenGLTexture::ClampToEdge);
    }

    _glReady = true;
    if (_markersDirty) {
        RebuildMarkerBuffer();
        _markersDirty = false;
    }
}

void Globe3DWidget::CompileShaders() {
    const char* globeVertexSrc = R"(
#version 330 core
layout(location = 0) in vec3 pos;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;

uniform mat4 mvp;

out vec3 vNormal;
out vec2 vUv;
out vec3 vWorldPos;

void main() {
    gl_Position = mvp * vec4(pos, 1.0);
    vNormal = normal;
    vUv = uv;
    // No separate model matrix - the sphere is static, unit-radius,
    // centered at the origin, so object-space `pos` already IS the
    // world-space position. Needed by the fragment shader's own
    // PerturbNormal (bump mapping without precomputed tangents - see
    // that function's own remarks).
    vWorldPos = pos;
}
)";
    // Night lights + bump-mapped terrain relief, 2026-09-10 (user: "is
    // there a more detailed 3d globe" - see this class's own header
    // remarks). Two real additions over the old flat-
    // shaded-plus-ambient-floor look:
    // 1. PerturbNormal reconstructs a per-fragment tangent/bitangent
    //    frame from screen-space derivatives of world position and UV
    //    (Christian Schuler's "bump mapping without tangents" technique)
    //    and perturbs the geometric normal by the bump texture's own
    //    local gradient - mountains/coastlines now pick up real shaded
    //    relief instead of being perfectly flat, with zero per-vertex
    //    tangent/bitangent attributes needed.
    // 2. The night hemisphere blends in the real city-lights texture
    //    instead of the old flat 0.16 ambient wash - `geoDiff` (the
    //    UN-perturbed geometric lighting term) drives this blend rather
    //    than the bump-perturbed `diff`, so city lights fade in smoothly
    //    across the true day/night terminator and don't flicker with
    //    every individual mountain's own bump-perturbed normal.
    const char* globeFragmentSrc = R"(
#version 330 core
in vec3 vNormal;
in vec2 vUv;
in vec3 vWorldPos;
out vec4 FragColor;

uniform sampler2D terrainTex;
uniform sampler2D nightTex;
uniform sampler2D bumpTex;
uniform vec3 lightDir;

vec3 PerturbNormal(vec3 N, vec3 worldPos, vec2 uv) {
    vec3 dp1 = dFdx(worldPos);
    vec3 dp2 = dFdy(worldPos);
    vec2 duv1 = dFdx(uv);
    vec2 duv2 = dFdy(uv);

    vec3 dp2perp = cross(dp2, N);
    vec3 dp1perp = cross(N, dp1);
    vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
    float invmax = inversesqrt(max(dot(T, T), dot(B, B)));
    T *= invmax;
    B *= invmax;

    float h = texture(bumpTex, uv).r;
    float hx = dFdx(h);
    float hy = dFdy(h);
    const float bumpStrength = 1.8;
    return normalize(N - (hx * T + hy * B) * bumpStrength);
}

void main() {
    vec3 geoNormal = normalize(vNormal);
    vec3 n = PerturbNormal(geoNormal, vWorldPos, vUv);
    float diff = max(dot(n, lightDir), 0.0);
    float geoDiff = max(dot(geoNormal, lightDir), 0.0);
    vec3 texColor = texture(terrainTex, vUv).rgb;
    vec3 nightColor = texture(nightTex, vUv).rgb;

    // Fixed world-space sun, not attached to the sphere's own rotation -
    // as the user orbits the camera around the (never-rotating) globe,
    // the lit hemisphere stays geographically fixed, same as how a real
    // planet's day side doesn't move just because you change viewpoint.
    // Dim ambient floor (0.05, down from the old flat 0.16) keeps
    // unlit night-side terrain faintly visible rather than pure black -
    // real city lights (nightColor) now carry the "reads as night, not
    // missing" job the old flat wash used to.
    float nightFactor = smoothstep(0.12, -0.05, geoDiff);
    vec3 lit = texColor * (0.05 + diff * 0.92) + nightColor * nightFactor;
    FragColor = vec4(clamp(lit, 0.0, 1.0), 1.0);
}
)";
    _globeProgram = new QOpenGLShaderProgram(this);
    _globeProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, globeVertexSrc);
    _globeProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, globeFragmentSrc);
    if (!_globeProgram->link()) {
        qWarning() << "Globe3DWidget: globe program link failed:" << _globeProgram->log();
    }

    // Worked-QSO dots + home marker + live DX spots - real teardrop "map
    // pin" mesh geometry now (2026-09-10, see this class's own header
    // remarks for the pushpin -> teardrop pivot), depth-tested against
    // the sphere above so a marker on the far side of the globe is
    // naturally hidden behind it, same as the old point sprites.
    // anchor/offset split, 2026-09-10: `anchor` is the pin's own tip
    // position on the globe surface (identical for every vertex of one
    // pin), `offset` is that vertex's fully CPU-rotated-and-scaled
    // position RELATIVE to the tip (see RebuildMarkerBuffer's own addPin
    // lambda). Keeping them separate - instead of just baking a single
    // final world position - is what lets the pulse-on-new-spot
    // animation below stay a cheap per-frame shader uniform instead of
    // rewriting the vertex buffer every frame (same reasoning as the old
    // point-sprite gl_PointSize pulse this replaces): scaling `offset`
    // by (1+pulseScale) grows the whole pin outward from its own
    // surface-anchored tip, exactly like the old sprite growing from its
    // own center did. pulseDuration(4.0)/pulseCycle(0.9) mirror
    // kPulseDurationSecs/kPulseCycleSecs in this file's own anonymous
    // namespace (GLSL can't reuse a C++ constant); maxExtra is now a
    // relative growth fraction (0.5 = 50% bigger at the peak of the
    // pulse) rather than the old literal extra-pixels value, since a
    // mesh has no single "size" to add pixels to. QSO dots/home marker
    // carry kNoPulseSentinel as their own spawnTime, which keeps `age`
    // permanently >= pulseDuration so pulseScale is always 0 for them.
    const char* markerVertexSrc = R"(
#version 330 core
layout(location = 0) in vec3 anchor;
layout(location = 1) in vec3 offset;
layout(location = 2) in vec3 normal;
layout(location = 3) in vec3 color;
layout(location = 4) in float spawnTime;

uniform mat4 mvp;
uniform float currentTime;

out vec3 vNormal;
out vec3 vColor;

void main() {
    float pulseScale = 0.0;
    float age = currentTime - spawnTime;
    const float pulseDuration = 4.0;
    if (age >= 0.0 && age < pulseDuration) {
        const float pulseCycle = 0.9;
        const float maxExtra = 0.5;
        float cyclePhase = mod(age, pulseCycle) / pulseCycle;
        float osc = abs(sin(cyclePhase * 3.14159265));
        float fadeOutT = 1.0 - age / pulseDuration;
        pulseScale = maxExtra * osc * fadeOutT;
    }

    vec3 worldPos = anchor + offset * (1.0 + pulseScale);
    gl_Position = mvp * vec4(worldPos, 1.0);
    vNormal = normal;
    vColor = color;
}
)";
    // Plain Lambert + a small specular highlight against a fixed key
    // light - same light direction the old point-sprite fake-sphere
    // shading used (2026-09-09 remarks, now superseded), kept for visual
    // continuity even though this is real per-vertex geometry now, not a
    // reconstructed-from-2D-offset fake normal. Fully opaque (no
    // discard/alpha) since this is a real solid mesh, not a circular
    // sprite cutout - paintGL's own marker draw call no longer needs
    // blending enabled for this layer.
    const char* markerFragmentSrc = R"(
#version 330 core
in vec3 vNormal;
in vec3 vColor;
out vec4 FragColor;

void main() {
    vec3 n = normalize(vNormal);
    vec3 lightDir = normalize(vec3(-0.4, 0.6, 0.7));
    float diffuse = max(dot(n, lightDir), 0.0);
    vec3 shaded = vColor * (0.35 + diffuse * 0.85);
    float specular = pow(max(dot(n, normalize(lightDir + vec3(0.0, 0.0, 1.0))), 0.0), 24.0) * 0.5;
    shaded += vec3(specular);
    FragColor = vec4(clamp(shaded, 0.0, 1.0), 1.0);
}
)";
    _markerProgram = new QOpenGLShaderProgram(this);
    _markerProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, markerVertexSrc);
    _markerProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, markerFragmentSrc);
    if (!_markerProgram->link()) {
        qWarning() << "Globe3DWidget: marker program link failed:" << _markerProgram->log();
    }

    // Great-circle tracking lines, 2026-09-09 (user: "the animated lines
    // we have on the coverage map") - see this class's own header remarks
    // (_trackingLineProgram) for the full story. dist is the cumulative
    // distance-along-path from the home end (built in RebuildMarkerBuffer,
    // real great-circle arc length in the same world units as
    // kMarkerRadius, NOT a normalized 0-1 fraction - keeps dash size
    // visually consistent across tracking lines of different real
    // lengths, unlike naively using the sample index). currentTime/
    // flowSpeed/dashLength/gapLength mirror CoverageMapWidget's own
    // kTrackingLineFlowPxPerSec/kTrackingLineDashLengthPx/
    // kTrackingLineGapLengthPx (coverage_map_widget.cpp) in SPIRIT, not
    // literal pixel-for-pixel values - "pixels per second" has no
    // meaning in 3D world-space, so these were re-tuned by eye against
    // the globe's own unit-sphere scale instead of copied numerically.
    const char* trackingLineVertexSrc = R"(
#version 330 core
layout(location = 0) in vec3 pos;
layout(location = 1) in vec3 color;
layout(location = 2) in float dist;

uniform mat4 mvp;

out vec3 vColor;
out float vDist;

void main() {
    gl_Position = mvp * vec4(pos, 1.0);
    vColor = color;
    vDist = dist;
}
)";
    const char* trackingLineFragmentSrc = R"(
#version 330 core
in vec3 vColor;
in float vDist;
out vec4 FragColor;

uniform float currentTime;

void main() {
    const float dashLength = 0.05;
    const float gapLength = 0.045;
    const float flowSpeed = 0.5; // world units/sec the dash pattern scrolls
    float cycle = dashLength + gapLength;
    float phase = mod(vDist - currentTime * flowSpeed, cycle);
    if (phase > dashLength) discard;
    FragColor = vec4(vColor, 0.75);
}
)";
    _trackingLineProgram = new QOpenGLShaderProgram(this);
    _trackingLineProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, trackingLineVertexSrc);
    _trackingLineProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, trackingLineFragmentSrc);
    if (!_trackingLineProgram->link()) {
        qWarning() << "Globe3DWidget: tracking line program link failed:" << _trackingLineProgram->log();
    }

    // Deep-space starfield - literal copy of Waterfall3DWidget's own
    // shader source (see this class's own header remarks on why it's
    // duplicated rather than shared).
    const char* starVertexSrc = R"(
#version 330 core
layout(location = 0) in vec2 pos;
out vec2 vUv;
void main() {
    gl_Position = vec4(pos, 0.999, 1.0);
    vUv = pos * 0.5 + 0.5;
}
)";
    const char* starFragmentSrc = R"(
#version 330 core
in vec2 vUv;
out vec4 FragColor;
uniform vec2 resolution;

float hash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

void main() {
    vec2 px = vUv * resolution;
    vec3 col = vec3(0.015, 0.0, 0.035);
    for (int layer = 0; layer < 3; layer++) {
        float cell = 46.0 - float(layer) * 14.0;
        vec2 cellId = floor(px / cell);
        float h = hash(cellId + float(layer) * 17.0);
        float threshold = 0.986 - float(layer) * 0.004;
        if (h > threshold) {
            vec2 starPos = (cellId + 0.5 + (hash(cellId + 3.1) - 0.5) * 0.6) * cell;
            float d = length(px - starPos);
            float twinkle = 0.6 + 0.4 * hash(cellId + 9.7);
            float brightness = smoothstep(2.2, 0.0, d) * twinkle;
            col += vec3(brightness) * mix(vec3(0.7, 0.8, 1.0), vec3(1.0), h);
        }
    }
    FragColor = vec4(col, 1.0);
}
)";
    _starfieldProgram = new QOpenGLShaderProgram(this);
    _starfieldProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, starVertexSrc);
    _starfieldProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, starFragmentSrc);
    if (!_starfieldProgram->link()) {
        qWarning() << "Globe3DWidget: starfield program link failed:" << _starfieldProgram->log();
    }

    const float quad[] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};
    _starfieldVAO.create();
    _starfieldVAO.bind();
    _starfieldBuffer.create();
    _starfieldBuffer.bind();
    _starfieldBuffer.allocate(quad, sizeof(quad));
    QOpenGLFunctions* starF = QOpenGLContext::currentContext()->functions();
    starF->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    starF->glEnableVertexAttribArray(0);
    _starfieldVAO.release();
    _starfieldBuffer.release();
}

void Globe3DWidget::SetupSphereMesh() {
    // Standard UV sphere - vertex = (position, normal, uv). Position and
    // normal are identical for a unit sphere centered at the origin (the
    // surface normal at any point IS that point's own direction from
    // center), so normal is just position again, not a separate
    // computation. uv follows the SAME (lon,lat)->(u,v) convention as the
    // flat Coverage tab's own LonLatToPixel (u=(lon+180)/360,
    // v=(90-lat)/180) so the identical world_terrain.png texture lands
    // correctly without any separate reprojection math.
    std::vector<float> vertices;
    vertices.reserve(static_cast<size_t>(kLatSegments + 1) * (kLonSegments + 1) * 8);
    for (int i = 0; i <= kLatSegments; i++) {
        double lat = 90.0 - (180.0 * i / kLatSegments);
        for (int j = 0; j <= kLonSegments; j++) {
            double lon = -180.0 + (360.0 * j / kLonSegments);
            QVector3D p = LatLonToSpherePos(lat, lon, 1.0f);
            float u = static_cast<float>((lon + 180.0) / 360.0);
            float v = static_cast<float>((90.0 - lat) / 180.0);
            vertices.insert(vertices.end(), {p.x(), p.y(), p.z(), p.x(), p.y(), p.z(), u, v});
        }
    }

    std::vector<uint32_t> indices;
    int cols = kLonSegments + 1;
    indices.reserve(static_cast<size_t>(kLatSegments) * kLonSegments * 6);
    for (int i = 0; i < kLatSegments; i++) {
        for (int j = 0; j < kLonSegments; j++) {
            uint32_t topLeft = static_cast<uint32_t>(i * cols + j);
            uint32_t topRight = topLeft + 1;
            uint32_t bottomLeft = static_cast<uint32_t>((i + 1) * cols + j);
            uint32_t bottomRight = bottomLeft + 1;
            indices.push_back(topLeft);
            indices.push_back(bottomLeft);
            indices.push_back(topRight);
            indices.push_back(topRight);
            indices.push_back(bottomLeft);
            indices.push_back(bottomRight);
        }
    }
    _sphereIndexCount = static_cast<int>(indices.size());

    _sphereVAO.create();
    _sphereVAO.bind();

    _sphereBuffer.create();
    _sphereBuffer.bind();
    _sphereBuffer.allocate(vertices.data(), static_cast<int>(vertices.size() * sizeof(float)));

    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();
    f->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(0));
    f->glEnableVertexAttribArray(0);
    f->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    f->glEnableVertexAttribArray(1);
    f->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(6 * sizeof(float)));
    f->glEnableVertexAttribArray(2);

    _sphereIndexBuffer.create();
    _sphereIndexBuffer.bind();
    _sphereIndexBuffer.allocate(indices.data(), static_cast<int>(indices.size() * sizeof(uint32_t)));

    _sphereVAO.release();
    _sphereBuffer.release();
    // Index buffer stays bound to the VAO's own tracked element-array
    // binding - same ordering caution as Waterfall3DWidget::SetupMesh's
    // own remarks (releasing it before the VAO release detaches it on
    // some drivers).

    _markerVAO.create();
    _markerVAO.bind();
    _markerBuffer.create();
    _markerBuffer.bind();
    _markerBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw); // rebuilt on every Refresh()
    // 13 floats/vertex: anchor(3) + offset(3) + normal(3) + color(3) +
    // spawnTime(1) - teardrop pin mesh, 2026-09-10 (see CompileShaders's
    // own marker vertex shader remarks for why anchor/offset are split
    // rather than one final world position).
    f->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 13 * sizeof(float), reinterpret_cast<void*>(0));
    f->glEnableVertexAttribArray(0);
    f->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 13 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    f->glEnableVertexAttribArray(1);
    f->glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 13 * sizeof(float), reinterpret_cast<void*>(6 * sizeof(float)));
    f->glEnableVertexAttribArray(2);
    f->glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, 13 * sizeof(float), reinterpret_cast<void*>(9 * sizeof(float)));
    f->glEnableVertexAttribArray(3);
    f->glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, 13 * sizeof(float), reinterpret_cast<void*>(12 * sizeof(float)));
    f->glEnableVertexAttribArray(4);
    _markerVAO.release();
    _markerBuffer.release();

    _trackingLineVAO.create();
    _trackingLineVAO.bind();
    _trackingLineBuffer.create();
    _trackingLineBuffer.bind();
    _trackingLineBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw); // rebuilt alongside the marker buffer
    // 7 floats/vertex: pos(3) + color(3) + dist(1) - see
    // _trackingLineProgram's own remarks for what dist means.
    f->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), reinterpret_cast<void*>(0));
    f->glEnableVertexAttribArray(0);
    f->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    f->glEnableVertexAttribArray(1);
    f->glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 7 * sizeof(float), reinterpret_cast<void*>(6 * sizeof(float)));
    f->glEnableVertexAttribArray(2);
    _trackingLineVAO.release();
    _trackingLineBuffer.release();
}

void Globe3DWidget::RebuildMarkerBuffer() {
    // Deliberately does NOT call makeCurrent()/doneCurrent() itself, 2026-
    // 08-29 (audit finding - real bug, reproduced the exact same crash
    // class opengl_spectrum_renderer.cpp's own UpdateSpectrumTexture BUGFIX
    // comment documents: releasing the GL context via doneCurrent() from
    // inside initializeGL()/mid-paintGL() is 100% reproducible-crash
    // territory, since Qt keeps using the context immediately afterward
    // for its own internal framebuffer setup). This function is called
    // from FOUR places with two different real contexts: Refresh()/
    // RebuildDxSpots() are plain Qt slots (context NOT current on entry,
    // need a real make/done pair - now wrapped at those call sites) vs.
    // initializeGL()/paintGL() where the context is ALREADY current and
    // must stay that way after this function returns (called bare, no
    // wrapping, at those two call sites) - same "push context management
    // out to the caller, who actually knows which situation it's in"
    // pattern UpdateSpectrumTexture's own remarks describe.
    // vertex = (anchorX,Y,Z, offsetX,Y,Z, normalX,Y,Z, r,g,b, spawnTime) -
    // 13 floats, matching SetupSphereMesh's own marker vertex-attribute
    // layout above. spawnTime is only ever real for a DX spot (see
    // kNoPulseSentinel's own remarks) - QSO dots/home marker always get
    // the sentinel so the shader's pulse branch never triggers for them.
    // Built from ONE shared unit teardrop mesh (BuildPinLocalMesh),
    // oriented per marker so its local tip-to-crown axis lands along
    // that marker's own outward-from-globe-center direction, then
    // appended into one combined buffer - same "CPU-transform a shared
    // shape into one big world-space buffer" convention this function
    // already uses for the tracking lines below.
    std::vector<QVector3D> pinLocalPositions, pinLocalNormals;
    BuildPinLocalMesh(pinLocalPositions, pinLocalNormals);

    std::vector<float> vertices;
    vertices.reserve((_points.size() + _dxSpotPoints.size() + DigitalSpots().size() + 1) * pinLocalPositions.size() * 13);
    auto addPin = [&](double lat, double lon, float pinHeight, float r, float g, float b, float spawnTime) {
        QVector3D anchor = LatLonToSpherePos(lat, lon, kMarkerRadius);
        QVector3D up = anchor.normalized(); // outward radial direction - sphere is centered at the origin
        QVector3D right, forward;
        OrthonormalBasisFromUp(up, right, forward);
        for (size_t i = 0; i < pinLocalPositions.size(); i++) {
            QVector3D lp = pinLocalPositions[i] * pinHeight;
            QVector3D offset = right * lp.x() + up * lp.y() + forward * lp.z();
            const QVector3D& ln = pinLocalNormals[i];
            QVector3D normal = right * ln.x() + up * ln.y() + forward * ln.z();
            vertices.insert(vertices.end(), {anchor.x(), anchor.y(), anchor.z(), offset.x(), offset.y(), offset.z(),
                                              normal.x(), normal.y(), normal.z(), r, g, b, spawnTime});
        }
    };

    // QSO dots first - same cyan as CoverageMapWidget's own dots.
    for (const auto& p : _points) {
        addPin(p.lat, p.lon, kPinHeightQso, 0.227f, 0.843f, 0.816f, kNoPulseSentinel);
    }
    // Live DX spots - same orange as CoverageMapWidget's own spot rings,
    // drawn after the (historical) worked dots so they read as the more
    // time-sensitive layer.
    for (const auto& s : _dxSpotPoints) {
        addPin(s.lat, s.lon, kPinHeightDxSpot, 1.0f, 0.541f, 0.239f, s.spawnTimeSecs);
    }
    // FT8/FT4/JT/WSPR decodes - green. Their times are on the shared clock, moved onto this globe's own for the shader.
    const float pulseNow = static_cast<float>(_pulseClock.elapsed()) / 1000.0f;
    const float digitalNow = DigitalClockSecs();
    for (const auto& s : DigitalSpots()) {
        addPin(s.lat, s.lon, kPinHeightDxSpot, 0.302f, 0.953f, 0.396f, pulseNow - (digitalNow - s.firstHeardSecs));
    }
    // Home marker last, drawn on top like CoverageMapWidget's own
    // paintEvent ordering - same amber, tallest pin (kPinHeightHome).
    if (_hasHome) {
        addPin(_homeLat, _homeLon, kPinHeightHome, 1.0f, 0.788f, 0.227f, kNoPulseSentinel);
    }
    _pinVertexCount = static_cast<int>(vertices.size() / 13);

    _markerBuffer.bind();
    if (!vertices.empty()) {
        _markerBuffer.allocate(vertices.data(), static_cast<int>(vertices.size() * sizeof(float)));
    } else {
        _markerBuffer.allocate(nullptr, 0);
    }
    _markerBuffer.release();

    // Great-circle tracking lines to every live spot, 2026-09-09 - see
    // _trackingLineProgram's own remarks for the full mechanism. Rebuilt
    // here (not a separate function) since it depends on the exact same
    // _hasHome/_dxSpotPoints inputs the marker buffer above just used.
    // vertex = (x,y,z, r,g,b, dist) - 7 floats, matching this class's own
    // tracking-line vertex-attribute layout (SetupSphereMesh). GL_LINES,
    // not GL_LINE_STRIP - each interior sample point is duplicated (once
    // as a segment's end, once as the next segment's start) so a single
    // flat glDrawArrays(GL_LINES, ...) call can draw every spot's line in
    // one pass with no primitive-restart/multiple-draw-call bookkeeping.
    std::vector<float> trackingVertices;
    if (_hasHome) {
        auto appendArcTo = [&](double lat, double lon, float lineR, float lineG, float lineB) {
            QVector3D prevPos;
            float prevDist = 0.0f;
            float cumulativeDist = 0.0f;
            for (int i = 0; i <= kGlobeTrackingLineSegments; i++) {
                double frac = static_cast<double>(i) / kGlobeTrackingLineSegments;
                auto p = GreatCircleIntermediatePoint(_homeLat, _homeLon, lat, lon, frac);
                QVector3D pos = LatLonToSpherePos(p.lat, p.lon, kMarkerRadius);
                if (i > 0) {
                    // Real 3D chord length, so the dashes look the same size on a short hop and a long one.
                    cumulativeDist += (pos - prevPos).length();
                    trackingVertices.insert(trackingVertices.end(),
                                             {prevPos.x(), prevPos.y(), prevPos.z(), lineR, lineG, lineB, prevDist});
                    trackingVertices.insert(trackingVertices.end(),
                                             {pos.x(), pos.y(), pos.z(), lineR, lineG, lineB, cumulativeDist});
                }
                prevPos = pos;
                prevDist = cumulativeDist;
            }
        };
        trackingVertices.reserve((_dxSpotPoints.size() + DigitalSpots().size()) * static_cast<size_t>(kGlobeTrackingLineSegments) * 2 * 7);
        // Amber for cluster spots, matching CoverageMapWidget's own tracking lines; green for decodes, like their pins.
        for (const auto& s : _dxSpotPoints) appendArcTo(s.lat, s.lon, 1.0f, 0.788f, 0.227f);
        for (const auto& s : DigitalSpots()) appendArcTo(s.lat, s.lon, 0.302f, 0.953f, 0.396f);
    }
    _trackingLineVertexCount = static_cast<int>(trackingVertices.size() / 7);

    _trackingLineBuffer.bind();
    if (!trackingVertices.empty()) {
        _trackingLineBuffer.allocate(trackingVertices.data(), static_cast<int>(trackingVertices.size() * sizeof(float)));
    } else {
        _trackingLineBuffer.allocate(nullptr, 0);
    }
    _trackingLineBuffer.release();
}

void Globe3DWidget::resizeGL(int, int) {}

void Globe3DWidget::RenderStarfield() {
    if (!_starfieldProgram) return;
    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();
    f->glDisable(GL_DEPTH_TEST);
    f->glDepthMask(GL_FALSE);
    _starfieldProgram->bind();
    _starfieldProgram->setUniformValue("resolution", QVector2D(static_cast<float>(width() * devicePixelRatioF()), static_cast<float>(height() * devicePixelRatioF()))); // device pixels, like gl_FragCoord
    _starfieldVAO.bind();
    f->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    _starfieldVAO.release();
    _starfieldProgram->release();
    f->glDepthMask(GL_TRUE);
    f->glEnable(GL_DEPTH_TEST);
}

void Globe3DWidget::paintGL() {
    if (_markersDirty) {
        RebuildMarkerBuffer();
        _markersDirty = false;
    }

    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();
    if (_transparentBackground) f->glClearColor(0.0f, 0.0f, 0.0f, 0.0f);   // a HUD: the globe floats with nothing behind it
    f->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    f->glViewport(0, 0, qRound(width() * devicePixelRatioF()), qRound(height() * devicePixelRatioF())); // device pixels, not logical (125 percent scaling drew it at 80 percent)

    if (!_transparentBackground) RenderStarfield();

    if (!_globeProgram || !_terrainTexture || _sphereIndexCount == 0) return;

    QMatrix4x4 proj;
    float aspect = height() > 0 ? static_cast<float>(width()) / height() : 1.0f;
    proj.perspective(45.0f, aspect, 0.1f, 100.0f);

    float yawRad = qDegreesToRadians(_yaw);
    float pitchRad = qDegreesToRadians(_pitch);
    QVector3D cameraPos(
        _distance * std::cos(pitchRad) * std::sin(yawRad), _distance * std::sin(pitchRad),
        _distance * std::cos(pitchRad) * std::cos(yawRad));
    QMatrix4x4 view;
    view.lookAt(cameraPos, QVector3D(0.0f, 0.0f, 0.0f), QVector3D(0.0f, 1.0f, 0.0f));
    QMatrix4x4 mvp = proj * view;
    _lastMvp = mvp; // HitTestDxSpot's own copy of exactly what got drawn this frame
    _lastCameraPos = cameraPos;

    QVector3D sunDir = QVector3D(0.4f, 0.55f, 0.72f).normalized();
    _globeProgram->bind();
    _globeProgram->setUniformValue("mvp", mvp);
    _globeProgram->setUniformValue("lightDir", sunDir);
    _globeProgram->setUniformValue("terrainTex", 0);
    _terrainTexture->bind(0);
    // Night lights + bump map, 2026-09-10 - see CompileShaders's own
    // globe fragment shader remarks. Bound only if the file actually
    // loaded (initializeGL's own null guard) - the shader still
    // references both samplers unconditionally, an unbound texture unit
    // just samples as black/0, a harmless graceful degradation rather
    // than a crash if either PNG is ever missing.
    _globeProgram->setUniformValue("nightTex", 1);
    if (_nightTexture) _nightTexture->bind(1);
    _globeProgram->setUniformValue("bumpTex", 2);
    if (_bumpTexture) _bumpTexture->bind(2);

    _sphereVAO.bind();
    f->glDrawElements(GL_TRIANGLES, _sphereIndexCount, GL_UNSIGNED_INT, nullptr);
    _sphereVAO.release();
    _globeProgram->release();

    if (_trackingLineProgram && _trackingLineVertexCount > 0) {
        // Drawn BEFORE markers, same layering as CoverageMapWidget's own
        // paintEvent (lines under the marker dots) - depth testing alone
        // handles the far-side-of-the-globe occlusion correctly either
        // way, this ordering is purely about lines-vs-markers overlap.
        f->glEnable(GL_BLEND);
        f->glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);   // the alpha channel stays right on a see-through background
        f->glLineWidth(1.5f); // best-effort - many core-profile drivers clamp this to 1.0, matches this app's own established "don't rely on wide lines" caution elsewhere
        _trackingLineProgram->bind();
        _trackingLineProgram->setUniformValue("mvp", mvp);
        _trackingLineProgram->setUniformValue("currentTime", static_cast<float>(_pulseClock.elapsed()) / 1000.0f);
        _trackingLineVAO.bind();
        f->glDrawArrays(GL_LINES, 0, _trackingLineVertexCount);
        _trackingLineVAO.release();
        _trackingLineProgram->release();
        f->glDisable(GL_BLEND);
    }

    if (_markerProgram && _pinVertexCount > 0) {
        // Opaque solid mesh now (2026-09-10 teardrop-pin rewrite) - no
        // blending needed, unlike the old circular point-sprite cutout.
        _markerProgram->bind();
        _markerProgram->setUniformValue("mvp", mvp);
        _markerProgram->setUniformValue("currentTime", static_cast<float>(_pulseClock.elapsed()) / 1000.0f);
        _markerVAO.bind();
        f->glDrawArrays(GL_TRIANGLES, 0, _pinVertexCount);
        _markerVAO.release();
        _markerProgram->release();
    }

    // Flag+callsign labels, 2026-08-28 (user: "show the callsign and a
    // country flag on all live spots on the maps") - QPainter-on-
    // QOpenGLWidget pass, same pattern OpenGLSpectrumRenderer's own DX
    // spot labels use (no makeCurrent/doneCurrent needed - Qt's own
    // documented way to mix QPainter into an already-current GL context
    // inside paintGL). Projects through the SAME mvp this frame just
    // drew with, with the identical backface check HitTestDxSpot uses,
    // so a label never appears for a marker that's actually hidden on
    // the far side of the globe.
    if (!_dxSpotPoints.empty()) {
        // BUGFIX (2026-08-28, user: "the text can[not] be seen") - two
        // GL state issues, both invisible on CoverageMapWidget's identical
        // code because that's a plain QWidget with no GL state at all:
        //
        // 1. GL_DEPTH_TEST is still enabled from this frame's 3D drawing
        //    (initializeGL turns it on once and nothing here turns it back
        //    off). QPainter's own text quads get depth-tested like any
        //    other draw - the dark outline pass below writes depth first,
        //    then the peach fill pass lands on the SAME pixels at
        //    (functionally) the same depth and loses the default GL_LESS
        //    test, so it never actually appears. Only the outline survives
        //    -> exactly the unreadable dark smear reported. Must be
        //    disabled for this whole overlay, then restored (next frame's
        //    sphere/marker draws need it back on).
        // 2. The marker block above leaves GL_BLEND disabled (or it was
        //    never enabled, if there were zero markers) - anti-aliased
        //    text needs blending to composite its edges correctly.
        f->glDisable(GL_DEPTH_TEST);
        f->glEnable(GL_BLEND);
        f->glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);   // the alpha channel stays right on a see-through background
        QPainter painter(this);
        // "Segoe UI Emoji" explicitly - same reasoning as
        // CoverageMapWidget's own identical font choice (see that
        // widget's paintEvent remarks). Cached as _dxLabelFont/
        // _dxCallsignFont members (2026-09-13 perf fix) instead of
        // constructed fresh every frame - see their own header remarks.
        painter.setFont(_dxLabelFont);
        const QFontMetrics& fm = _dxLabelFontMetrics;
        // Plain (non-color) font for the callsign portion - see
        // DxSpotPoint::flag's own header remarks for why the callsign
        // can't just be drawn with the emoji font above.

        // Candidate labels for every front-facing spot, most-prominent
        // (most directly facing the camera, i.e. least foreshortened near
        // the limb) first. Real DX activity clusters hard around Europe,
        // and the sphere's own perspective compresses that cluster even
        // further near the horizon - 2026-08-28 fix for labels landing on
        // top of each other there and turning unreadable. Prominence, not
        // just draw order, decides who wins a contested spot.
        struct LabelCandidate {
            QPointF pos;
            QRectF rect;
            const DxSpotPoint* spot;
            float prominence;
        };
        std::vector<LabelCandidate> candidates;
        candidates.reserve(_dxSpotPoints.size());
        for (const auto& s : _dxSpotPoints) {
            QVector3D worldPos = LatLonToSpherePos(s.lat, s.lon, kMarkerRadius);
            float prominence = QVector3D::dotProduct(worldPos, cameraPos);
            if (prominence <= 0.0f) continue; // far side, see HitTestDxSpot's own remarks

            QVector4D clip = mvp * QVector4D(worldPos, 1.0f);
            if (clip.w() <= 0.0f) continue;
            float ndcX = clip.x() / clip.w();
            float ndcY = clip.y() / clip.w();
            float screenX = (ndcX * 0.5f + 0.5f) * static_cast<float>(width());
            float screenY = (1.0f - (ndcY * 0.5f + 0.5f)) * static_cast<float>(height());

            QPointF labelPos(screenX + kDxSpotLabelOffsetPx * 0.5f + 3, screenY - kDxSpotLabelOffsetPx * 0.5f - 2);
#ifdef Q_OS_LINUX
            // The flag font stores each flag as a small PNG, unpacked again every time it is measured or drawn (it was the
            // globe's own largest cost on Linux, 2026-12-27), so each label is measured, and each flag drawn, only once.
            static QHash<QString, QRect> labelRects;
            if (labelRects.size() > 4000) labelRects.clear();
            auto measured = labelRects.constFind(s.label);
            if (measured == labelRects.constEnd()) measured = labelRects.insert(s.label, fm.boundingRect(s.label));
            QRectF textRect = QRectF(*measured).translated(labelPos);
#else
            QRectF textRect = QRectF(fm.boundingRect(s.label)).translated(labelPos);
#endif
            candidates.push_back({labelPos, textRect, &s, prominence});
        }
        std::sort(candidates.begin(), candidates.end(),
                  [](const auto& a, const auto& b) { return a.prominence > b.prominence; });

        constexpr qreal kLabelPaddingPx = 2.0;
        std::vector<QRectF> placedRects;
        placedRects.reserve(candidates.size());
        for (const auto& c : candidates) {
            QRectF padded = c.rect.adjusted(-kLabelPaddingPx, -kLabelPaddingPx, kLabelPaddingPx, kLabelPaddingPx);
            bool overlaps = std::any_of(placedRects.begin(), placedRects.end(),
                                        [&](const QRectF& r) { return r.intersects(padded); });
            if (overlaps) continue; // a more prominent label already claimed this screen area
            placedRects.push_back(padded);

            // Flag (if any) drawn with the color-emoji font in whatever
            // color that font itself renders it - then the callsign drawn
            // separately with a plain font in bright green (2026-08-28,
            // user: "change the spots text colour to bright green").
            // ROOT CAUSE of the "text is always black no matter what
            // color I set" bug: "Segoe UI Emoji" is a color font, and
            // Qt's GL-accelerated text path renders color-font glyphs -
            // including its plain ASCII ones, not just the flag glyph -
            // as fixed color bitmaps that ignore QPainter's pen entirely.
            // A normal font for the callsign sidesteps that; see
            // DxSpotPoint::flag's own header remarks.
#ifdef Q_OS_LINUX
            qreal flagAdvance = 0.0;
            if (!c.spot->flag.isEmpty()) {
                static QHash<QString, std::pair<QImage, qreal>> flags;   // QImage: safe to keep until the program ends
                const qreal ratio = devicePixelRatioF();
                const QString key = c.spot->flag + QString::number(ratio);
                auto drawn = flags.constFind(key);
                if (drawn == flags.constEnd()) {
                    const int advance = fm.horizontalAdvance(c.spot->flag);
                    QImage image((QSizeF(advance + 2, fm.height()) * ratio).toSize(), QImage::Format_ARGB32_Premultiplied);
                    image.setDevicePixelRatio(ratio);
                    image.fill(Qt::transparent);
                    QPainter once(&image);
                    once.setFont(_dxLabelFont);
                    once.drawText(QPointF(0, fm.ascent()), c.spot->flag);
                    once.end();
                    drawn = flags.insert(key, {image, advance});
                }
                painter.drawImage(c.pos - QPointF(0, fm.ascent()), drawn->first);
                flagAdvance = drawn->second;
            }
#else
            painter.setFont(_dxLabelFont);
            painter.drawText(c.pos, c.spot->flag);
            qreal flagAdvance = c.spot->flag.isEmpty() ? 0.0 : fm.horizontalAdvance(c.spot->flag);
#endif
            painter.setFont(_dxCallsignFont);
            painter.setPen(QColor("#39ff14"));
            painter.drawText(c.pos + QPointF(flagAdvance, 0), QString::fromStdString(c.spot->call));
        }
        painter.end();
        f->glEnable(GL_DEPTH_TEST); // restore for next frame's sphere/marker draws
    }
}

int Globe3DWidget::HitTestDxSpot(const QPoint& pos) const {
    int best = -1;
    float bestDist = kSpotHitRadiusPx;
    for (size_t i = 0; i < _dxSpotPoints.size(); i++) {
        QVector3D worldPos = LatLonToSpherePos(_dxSpotPoints[i].lat, _dxSpotPoints[i].lon, kMarkerRadius);

        // Backface check - a marker on the far side of the globe has its
        // own outward normal (== worldPos direction, unit sphere) facing
        // AWAY from the camera. Cheap analytic equivalent of a depth-
        // buffer occlusion test since the sphere itself is the only thing
        // that can occlude a marker here.
        if (QVector3D::dotProduct(worldPos, _lastCameraPos) <= 0.0f) continue;

        QVector4D clip = _lastMvp * QVector4D(worldPos, 1.0f);
        if (clip.w() <= 0.0f) continue; // behind the camera
        float ndcX = clip.x() / clip.w();
        float ndcY = clip.y() / clip.w();
        float screenX = (ndcX * 0.5f + 0.5f) * static_cast<float>(width());
        float screenY = (1.0f - (ndcY * 0.5f + 0.5f)) * static_cast<float>(height()); // NDC is y-up, screen is y-down

        float dx = screenX - static_cast<float>(pos.x());
        float dy = screenY - static_cast<float>(pos.y());
        float dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= bestDist) {
            bestDist = dist;
            best = static_cast<int>(i);
        }
    }
    return best;
}

void Globe3DWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        _dragging = true;
        _lastMousePos = event->pos();
        _pressPos = event->pos();
    }
}

void Globe3DWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!_dragging) return;
    QPoint delta = event->pos() - _lastMousePos;
    _lastMousePos = event->pos();
    _yaw -= static_cast<float>(delta.x()) * 0.4f;
    _pitch = std::clamp(_pitch + static_cast<float>(delta.y()) * 0.4f, -89.0f, 89.0f);
    update();
}

void Globe3DWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    _dragging = false;

    // A real drag (rotated the globe) shouldn't also fire a tune - only
    // treat this as a spot click if the press and release landed close
    // together (see kClickMoveTolerancePx's own remarks).
    QPoint moved = event->pos() - _pressPos;
    if (std::sqrt(static_cast<float>(moved.x() * moved.x() + moved.y() * moved.y())) > kClickMoveTolerancePx) return;

    int idx = HitTestDxSpot(event->pos());
    if (idx < 0) return;
    const DxSpotPoint& s = _dxSpotPoints[static_cast<size_t>(idx)];
    emit SpotClicked(s.freqKhz, QString::fromStdString(s.mode));
}

void Globe3DWidget::wheelEvent(QWheelEvent* event) {
    float steps = static_cast<float>(event->angleDelta().y()) / 120.0f;
    _distance = std::clamp(_distance - steps * 0.2f, 1.4f, 8.0f);
    update();
}

} // namespace hl2::gui
