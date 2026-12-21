#include "qrhi_render_retry.hpp"
#include "qrhi_globe_3d_widget.hpp"
#include "display_refresh.hpp"
#include "dx_cluster_panel.hpp"
#include "hl2/logbook/dxcc_lookup.hpp"
#include "hl2/logbook/geo_math.hpp"
#include "radio_constants.hpp"
#include "solar_position.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QTimer>
#include <QVector4D>
#include <QWheelEvent>
#include <QtMath>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <unordered_set>

using namespace hl2::logbook;

namespace hl2::gui {

namespace {
constexpr float kMarkerRadius = 1.006f;
constexpr float kQsoDotSize = 6.0f;
constexpr float kHomeDotSize = 11.0f;
// Bumped 9->14, 2026-09-09 - see globe_marker.frag's own remarks for the
// paired shading change (same real change as Globe3DWidget's own, kept in
// sync between the two renderers as this file's own header comment already
// requires for every other rendering constant).
constexpr float kDxSpotDotSize = 14.0f;
constexpr int kDxSpotRefreshMs = 5000;
constexpr float kSpotHitRadiusPx = 10.0f;
constexpr float kClickMoveTolerancePx = 5.0f;
constexpr int kAutoRotateIntervalMs = 33;
constexpr float kPulseDurationSecs = 4.0f;
constexpr float kNoPulseSentinel = -1.0e6f;
// Tracking lines, 2026-09-09 - matches Globe3DWidget's own
// kGlobeTrackingLineSegments (globe_3d_widget.cpp) so both renderers
// sample the curve identically.
constexpr int kGlobeTrackingLineSegments = 48;

// WSPR/FT8/FT4 decode spots, 2026-10-02 - a distinct bright green (vs DX
// spots' orange, home's gold, worked-QSO dots' teal) so a decode this
// radio actually made is visually distinguishable at a glance from a
// third-party DX cluster spot report. kDigitalSpotMaxAgeSecs prunes
// AddDigitalSpot's own list on every call - there's no "expired" push
// event the way DxClusterPanel gives RebuildDxSpots one, so this is the
// only pruning WSPR/FT8/FT4 decodes get. 20 minutes keeps a reasonable
// recent-activity picture on screen without growing unbounded over a
// long monitoring session.
constexpr float kDigitalSpotDotSize = 14.0f;
constexpr float kDigitalSpotMaxAgeSecs = 20.0f * 60.0f;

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

QShader LoadBakedShader(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning() << "QRhiGlobe3DWidget: failed to open baked shader" << path;
        return QShader();
    }
    return QShader::fromSerialized(f.readAll());
}

struct GlobeUboData { float mvp[16]; float lightDir[4]; };
struct MarkerUboData { float mvp[16]; float cameraRight[4]; float cameraUp[4]; float misc[4]; };
// misc.x = currentTime, matching MarkerUboData's own convention.
struct TrackingLineUboData { float mvp[16]; float misc[4]; };
} // namespace

QRhiGlobe3DWidget::QRhiGlobe3DWidget(QWidget* parent, GpuRendererBackend backend) : QRhiWidget(parent) {
    setMinimumSize(360, 300);
    setMouseTracking(false);
    // See gpu_renderer_backend.hpp's own remarks - MainWindow only passes
    // Direct3D11 once it has also skipped constructing the raw-OpenGL
    // Globe3DWidget for the whole window (Phase 5).
    setApi(backend == GpuRendererBackend::Direct3D11 ? QRhiWidget::Api::Direct3D11 : QRhiWidget::Api::OpenGL);
    InstallRenderFailedRetry(this, "QRhiGlobe3DWidget");
    setSampleCount(4);
    _pulseClock.start();

    _autoRotateTimer = new QTimer(this);
    // One tick per screen frame; spin by elapsed time so the speed ("degrees per 33 ms") is unchanged.
    connect(_autoRotateTimer, &QTimer::timeout, this, [this, clock = QElapsedTimer()]() mutable {
        const double elapsedMs = clock.isValid() ? static_cast<double>(clock.restart()) : (clock.start(), static_cast<double>(kAutoRotateIntervalMs));
        if (_dragging) return;
        // With the spin off the globe must still be redrawn while there are lines, or their dashes stand still.
        if (_autoRotateDegPerTick == 0.0f) {
            if (_trackingLineVertexCount > 0) update();
            return;
        }
        _yaw += _autoRotateDegPerTick * static_cast<float>(std::min(elapsedMs, 100.0) / kAutoRotateIntervalMs);
        update();
    });
    _autoRotateTimer->start(FrameIntervalMs(this));

    UpdateLightDirForNow(); // seed a real value before the first render(), not the fixed placeholder
    _lightDirTimer = new QTimer(this);
    connect(_lightDirTimer, &QTimer::timeout, this, &QRhiGlobe3DWidget::UpdateLightDirForNow);
    _lightDirTimer->start(60'000); // the sun's own position barely moves minute to minute
}

void QRhiGlobe3DWidget::UpdateLightDirForNow() {
    const QDateTime nowUtc = QDateTime::currentDateTimeUtc();
    const int dayOfYear = nowUtc.date().dayOfYear();
    const double utcHours = nowUtc.time().hour() + nowUtc.time().minute() / 60.0 + nowUtc.time().second() / 3600.0;
    const auto subsolar = ComputeSubsolarPoint(dayOfYear, utcHours);
    _lightDir = LatLonToSpherePos(subsolar.latitudeDeg, subsolar.longitudeDeg, 1.0f);
    update();
}

QRhiGlobe3DWidget::~QRhiGlobe3DWidget() = default;

void QRhiGlobe3DWidget::SetRepo(QsoRepository* repo) {
    _repo = repo;
    Refresh();
}

void QRhiGlobe3DWidget::SetLogKey(const std::string& logKey) {
    _logKey = logKey;
    Refresh();
    RebuildDxSpots();
}

void QRhiGlobe3DWidget::SetTunedBand(const std::string& band) {
    _tunedBand = band;
    RebuildDxSpots();
}

void QRhiGlobe3DWidget::Refresh() {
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
            if (!seenCalls.insert(q.call).second) continue;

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

    // Deliberately does NOT touch rhi()/buffers here - see
    // RebuildMarkerBuffer's own remarks. The actual rebuild happens at the
    // start of the next render().
    _markersDirty = true;
    update();
}

void QRhiGlobe3DWidget::SetDxClusterPanel(DxClusterPanel* panel) {
    _dxClusterPanel = panel;
    if (_dxClusterPanel) {
        connect(_dxClusterPanel, &DxClusterPanel::SpotReceived, this, [this](const hl2::dxcluster::Spot&) { RebuildDxSpots(); });
        if (!_dxSpotRefreshTimer) {
            _dxSpotRefreshTimer = new QTimer(this);
            connect(_dxSpotRefreshTimer, &QTimer::timeout, this, &QRhiGlobe3DWidget::RebuildDxSpots);
        }
        _dxSpotRefreshTimer->start(kDxSpotRefreshMs);
    }
    RebuildDxSpots();
}

void QRhiGlobe3DWidget::RebuildDxSpots() {
    _dxSpotPoints.clear();
    std::unordered_map<std::string, float> nextFirstSeenAt;
    float nowSecs = static_cast<float>(_pulseClock.elapsed()) / 1000.0f;
    bool anyStillPulsing = false;

    if (_dxClusterPanel) {
        bool isElevenM = (_logKey == "11m");
        for (const auto& spot : _dxClusterPanel->CurrentSpots()) {
            bool spotIsElevenM = QString::fromStdString(spot.band).toUpper() == "11M";
            if (spotIsElevenM != isElevenM) continue;

            // Real per-band narrowing, 2026-09-10 - see SetTunedBand's
            // own remarks.
            if (!_tunedBand.empty() && QString::fromStdString(spot.band).toUpper() != QString::fromStdString(_tunedBand).toUpper()) continue;

            auto latLon = LookupLatLon(spot.dx, isElevenM ? std::optional<std::string>("11M") : std::nullopt);
            if (!latLon.has_value()) continue;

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

    if (anyStillPulsing) EnsurePulseAnimRunning();

    _markersDirty = true;
    update();
}

void QRhiGlobe3DWidget::EnsurePulseAnimRunning() {
    if (!_pulseAnimTimer) {
        _pulseAnimTimer = new QTimer(this);
        connect(_pulseAnimTimer, &QTimer::timeout, this, [this] {
            update();
            float tickNowSecs = static_cast<float>(_pulseClock.elapsed()) / 1000.0f;
            bool stillPulsing = std::any_of(_dxSpotPoints.begin(), _dxSpotPoints.end(), [&](const DxSpotPoint& s) {
                return tickNowSecs - s.spawnTimeSecs < kPulseDurationSecs;
            }) || std::any_of(_digitalSpotPoints.begin(), _digitalSpotPoints.end(), [&](const DigitalSpotPoint& s) {
                return tickNowSecs - s.spawnTimeSecs < kPulseDurationSecs;
            });
            if (!stillPulsing) _pulseAnimTimer->stop();
        });
    }
    if (!_pulseAnimTimer->isActive()) _pulseAnimTimer->start(FrameIntervalMs(this));
}

void QRhiGlobe3DWidget::AddDigitalSpot(const QString& call, const QString& locator, const QString& mode) {
    auto latLon = MaidenheadToLatLon(locator);
    if (!latLon.has_value()) return; // not a real grid (e.g. an FT8 signal report like "-10") - see this method's own header remarks

    float nowSecs = static_cast<float>(_pulseClock.elapsed()) / 1000.0f;
    DigitalSpotPoint point;
    point.call = call.toStdString();
    point.mode = mode.toStdString();
    point.lat = latLon->first;
    point.lon = latLon->second;
    point.label = mode + " " + call;
    point.spawnTimeSecs = nowSecs;
    _digitalSpotPoints.push_back(std::move(point));

    // Age-based pruning (see kDigitalSpotMaxAgeSecs's own remarks) -
    // std::erase_if would need <vector>'s C++20 free function, which
    // isn't pulled in elsewhere in this file; a plain remove_if+erase is
    // the same cost for a list this small (decodes arrive at most every
    // few seconds, never per-frame).
    _digitalSpotPoints.erase(
        std::remove_if(_digitalSpotPoints.begin(), _digitalSpotPoints.end(),
                        [&](const DigitalSpotPoint& s) { return nowSecs - s.spawnTimeSecs > kDigitalSpotMaxAgeSecs; }),
        _digitalSpotPoints.end());

    EnsurePulseAnimRunning();
    _markersDirty = true;
    update();
}

void QRhiGlobe3DWidget::CompileResources() {
    if (_globePipeline) return; // already built

    QRhi* r = rhi();

    _globeUniformBuffer = r->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(GlobeUboData));
    _globeUniformBuffer->create();
    _markerUniformBuffer = r->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(MarkerUboData));
    _markerUniformBuffer->create();
    _starfieldUniformBuffer = r->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 16);
    _starfieldUniformBuffer->create();

    // Terrain texture - the same resources/world_terrain.png file
    // CoverageMapWidget/Waterfall3DWidget's own OpenGL twin already load.
    QRhiResourceUpdateBatch* initUpdates = r->nextResourceUpdateBatch();
    QString terrainPath = QDir(QCoreApplication::applicationDirPath()).filePath("resources/world_terrain.png");
    QImage terrainImage(terrainPath);
    if (!terrainImage.isNull()) {
        // Not flipped: the first row (north) must land at v=0, the north pole in BuildSphereMesh.
        QImage upload = terrainImage.convertToFormat(QImage::Format_RGBA8888);
        _terrainTexture = r->newTexture(QRhiTexture::RGBA8, upload.size(), 1,
                                         QRhiTexture::MipMapped | QRhiTexture::UsedWithGenerateMips);
        _terrainTexture->create();
        initUpdates->uploadTexture(_terrainTexture, upload);
        initUpdates->generateMips(_terrainTexture);
    } else {
        // Fallback 1x1 white texture - keeps the SRB/pipeline valid even
        // if the asset is missing (e.g. a dev build tree layout issue),
        // matching this app's general "degrade, don't crash" convention.
        _terrainTexture = r->newTexture(QRhiTexture::RGBA8, QSize(1, 1), 1, {});
        _terrainTexture->create();
        const uint8_t white[4] = {255, 255, 255, 255};
        QRhiTextureSubresourceUploadDescription sub(white, 4);
        initUpdates->uploadTexture(_terrainTexture, QRhiTextureUploadDescription({QRhiTextureUploadEntry(0, 0, sub)}));
    }
    _terrainSampler = r->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::Linear,
                                     QRhiSampler::Repeat, QRhiSampler::ClampToEdge);
    _terrainSampler->create();

    _globeSrb = r->newShaderResourceBindings();
    _globeSrb->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, _globeUniformBuffer),
        QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, _terrainTexture, _terrainSampler),
    });
    _globeSrb->create();

    _markerSrb = r->newShaderResourceBindings();
    _markerSrb->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, _markerUniformBuffer),
    });
    _markerSrb->create();

    _starfieldSrb = r->newShaderResourceBindings();
    _starfieldSrb->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::FragmentStage, _starfieldUniformBuffer),
    });
    _starfieldSrb->create();

    // Globe pipeline
    const QShader globeVs = LoadBakedShader(QStringLiteral(":/shaders/shaders/globe_sphere.vert.qsb"));
    const QShader globeFs = LoadBakedShader(QStringLiteral(":/shaders/shaders/globe_sphere.frag.qsb"));
    QRhiVertexInputLayout globeLayout;
    globeLayout.setBindings({QRhiVertexInputBinding(sizeof(SphereVertex))});
    globeLayout.setAttributes({
        QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float3, 0),
        QRhiVertexInputAttribute(0, 1, QRhiVertexInputAttribute::Float3, 3 * sizeof(float)),
        QRhiVertexInputAttribute(0, 2, QRhiVertexInputAttribute::Float2, 6 * sizeof(float)),
    });
    _globePipeline = r->newGraphicsPipeline();
    _globePipeline->setTopology(QRhiGraphicsPipeline::Triangles);
    _globePipeline->setCullMode(QRhiGraphicsPipeline::None);
    _globePipeline->setDepthTest(true);
    _globePipeline->setDepthWrite(true);
    _globePipeline->setSampleCount(sampleCount());
    _globePipeline->setShaderStages({{QRhiShaderStage::Vertex, globeVs}, {QRhiShaderStage::Fragment, globeFs}});
    _globePipeline->setVertexInputLayout(globeLayout);
    _globePipeline->setShaderResourceBindings(_globeSrb);
    _globePipeline->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
    _globePipeline->create();

    // Marker pipeline - instanced billboard quads, see this class's own
    // header remarks.
    const QShader markerVs = LoadBakedShader(QStringLiteral(":/shaders/shaders/globe_marker.vert.qsb"));
    const QShader markerFs = LoadBakedShader(QStringLiteral(":/shaders/shaders/globe_marker.frag.qsb"));
    QRhiVertexInputLayout markerLayout;
    markerLayout.setBindings({
        QRhiVertexInputBinding(2 * sizeof(float)), // binding 0: quad corner, per-vertex
        QRhiVertexInputBinding(sizeof(MarkerInstance), QRhiVertexInputBinding::PerInstance, 1), // binding 1: marker data, per-instance
    });
    markerLayout.setAttributes({
        QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float2, 0),
        QRhiVertexInputAttribute(1, 1, QRhiVertexInputAttribute::Float3, 0),
        QRhiVertexInputAttribute(1, 2, QRhiVertexInputAttribute::Float3, 3 * sizeof(float)),
        QRhiVertexInputAttribute(1, 3, QRhiVertexInputAttribute::Float, 6 * sizeof(float)),
        QRhiVertexInputAttribute(1, 4, QRhiVertexInputAttribute::Float, 7 * sizeof(float)),
    });
    QRhiGraphicsPipeline::TargetBlend markerBlend;
    markerBlend.enable = true;
    _markerPipeline = r->newGraphicsPipeline();
    _markerPipeline->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    _markerPipeline->setCullMode(QRhiGraphicsPipeline::None);
    _markerPipeline->setDepthTest(true);
    _markerPipeline->setDepthWrite(false); // matches the original's own translucent point sprites (depth-tested against the sphere, not each other)
    _markerPipeline->setTargetBlends({markerBlend});
    _markerPipeline->setSampleCount(sampleCount());
    _markerPipeline->setShaderStages({{QRhiShaderStage::Vertex, markerVs}, {QRhiShaderStage::Fragment, markerFs}});
    _markerPipeline->setVertexInputLayout(markerLayout);
    _markerPipeline->setShaderResourceBindings(_markerSrb);
    _markerPipeline->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
    _markerPipeline->create();

    const float quad[] = {-0.5f, -0.5f, 0.5f, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f};
    _markerQuadBuffer = r->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, sizeof(quad));
    _markerQuadBuffer->create();
    initUpdates->uploadStaticBuffer(_markerQuadBuffer, quad);

    // Tracking line pipeline, 2026-09-09 - see TrackingLineVertex's own
    // remarks. Plain (non-instanced) vertex buffer, Lines topology -
    // simpler than the marker pipeline above (no billboard-quad
    // expansion), but needs its own UBO/SRB since the fragment stage
    // (unlike the marker one) reads currentTime directly for the
    // scrolling dash pattern - bound to BOTH stages, matching _globeSrb's
    // own dual-stage binding rather than the marker SRB's vertex-only one.
    const QShader trackingLineVs = LoadBakedShader(QStringLiteral(":/shaders/shaders/globe_tracking_line.vert.qsb"));
    const QShader trackingLineFs = LoadBakedShader(QStringLiteral(":/shaders/shaders/globe_tracking_line.frag.qsb"));
    _trackingLineUniformBuffer = r->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(TrackingLineUboData));
    _trackingLineUniformBuffer->create();
    _trackingLineSrb = r->newShaderResourceBindings();
    _trackingLineSrb->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, _trackingLineUniformBuffer),
    });
    _trackingLineSrb->create();
    QRhiVertexInputLayout trackingLineLayout;
    trackingLineLayout.setBindings({QRhiVertexInputBinding(sizeof(TrackingLineVertex))});
    trackingLineLayout.setAttributes({
        QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float3, 0),
        QRhiVertexInputAttribute(0, 1, QRhiVertexInputAttribute::Float3, 3 * sizeof(float)),
        QRhiVertexInputAttribute(0, 2, QRhiVertexInputAttribute::Float, 6 * sizeof(float)),
    });
    QRhiGraphicsPipeline::TargetBlend trackingLineBlend;
    trackingLineBlend.enable = true;
    _trackingLinePipeline = r->newGraphicsPipeline();
    _trackingLinePipeline->setTopology(QRhiGraphicsPipeline::Lines);
    _trackingLinePipeline->setCullMode(QRhiGraphicsPipeline::None);
    _trackingLinePipeline->setDepthTest(true);
    _trackingLinePipeline->setDepthWrite(false); // matches the marker pipeline's own translucent-not-occluding-itself choice
    _trackingLinePipeline->setTargetBlends({trackingLineBlend});
    _trackingLinePipeline->setSampleCount(sampleCount());
    _trackingLinePipeline->setShaderStages({{QRhiShaderStage::Vertex, trackingLineVs}, {QRhiShaderStage::Fragment, trackingLineFs}});
    _trackingLinePipeline->setVertexInputLayout(trackingLineLayout);
    _trackingLinePipeline->setShaderResourceBindings(_trackingLineSrb);
    _trackingLinePipeline->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
    _trackingLinePipeline->create();

    // Starfield pipeline - reuses Phase 3's already-baked shaders
    // (byte-for-byte the same source, see this class's own header
    // remarks on why it was never split out separately).
    const QShader starVs = LoadBakedShader(QStringLiteral(":/shaders/shaders/waterfall3d_starfield.vert.qsb"));
    const QShader starFs = LoadBakedShader(QStringLiteral(":/shaders/shaders/waterfall3d_starfield.frag.qsb"));
    QRhiVertexInputLayout starLayout;
    starLayout.setBindings({QRhiVertexInputBinding(2 * sizeof(float))});
    starLayout.setAttributes({QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float2, 0)});
    _starfieldPipeline = r->newGraphicsPipeline();
    _starfieldPipeline->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    _starfieldPipeline->setCullMode(QRhiGraphicsPipeline::None);
    _starfieldPipeline->setDepthTest(false);
    _starfieldPipeline->setDepthWrite(false);
    _starfieldPipeline->setSampleCount(sampleCount());
    _starfieldPipeline->setShaderStages({{QRhiShaderStage::Vertex, starVs}, {QRhiShaderStage::Fragment, starFs}});
    _starfieldPipeline->setVertexInputLayout(starLayout);
    _starfieldPipeline->setShaderResourceBindings(_starfieldSrb);
    _starfieldPipeline->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
    _starfieldPipeline->create();

    const float starQuad[] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};
    _starfieldVertexBuffer = r->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, sizeof(starQuad));
    _starfieldVertexBuffer->create();
    initUpdates->uploadStaticBuffer(_starfieldVertexBuffer, starQuad);

    BuildSphereMesh(initUpdates);

    _pendingInitUpdates = initUpdates;
    _resourcesReady = true;
}

void QRhiGlobe3DWidget::BuildSphereMesh(QRhiResourceUpdateBatch* updates) {
    std::vector<SphereVertex> vertices;
    vertices.reserve(static_cast<size_t>(kLatSegments + 1) * (kLonSegments + 1));
    for (int i = 0; i <= kLatSegments; i++) {
        double lat = 90.0 - (180.0 * i / kLatSegments);
        for (int j = 0; j <= kLonSegments; j++) {
            double lon = -180.0 + (360.0 * j / kLonSegments);
            QVector3D p = LatLonToSpherePos(lat, lon, 1.0f);
            float u = static_cast<float>((lon + 180.0) / 360.0);
            float v = static_cast<float>((90.0 - lat) / 180.0);
            vertices.push_back({p.x(), p.y(), p.z(), p.x(), p.y(), p.z(), u, v});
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

    QRhi* r = rhi();
    _sphereVertexBuffer = r->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer,
                                        static_cast<quint32>(vertices.size() * sizeof(SphereVertex)));
    _sphereVertexBuffer->create();
    updates->uploadStaticBuffer(_sphereVertexBuffer, vertices.data());

    _sphereIndexBuffer = r->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer,
                                       static_cast<quint32>(indices.size() * sizeof(uint32_t)));
    _sphereIndexBuffer->create();
    updates->uploadStaticBuffer(_sphereIndexBuffer, indices.data());
}

void QRhiGlobe3DWidget::initialize(QRhiCommandBuffer* cb) {
    Q_UNUSED(cb);
    CompileResources();
}

void QRhiGlobe3DWidget::releaseResources() {
    delete _globePipeline; _globePipeline = nullptr;
    delete _markerPipeline; _markerPipeline = nullptr;
    delete _starfieldPipeline; _starfieldPipeline = nullptr;
    delete _globeSrb; _globeSrb = nullptr;
    delete _markerSrb; _markerSrb = nullptr;
    delete _starfieldSrb; _starfieldSrb = nullptr;
    delete _globeUniformBuffer; _globeUniformBuffer = nullptr;
    delete _markerUniformBuffer; _markerUniformBuffer = nullptr;
    delete _starfieldUniformBuffer; _starfieldUniformBuffer = nullptr;
    delete _terrainTexture; _terrainTexture = nullptr;
    delete _terrainSampler; _terrainSampler = nullptr;
    delete _sphereVertexBuffer; _sphereVertexBuffer = nullptr;
    delete _sphereIndexBuffer; _sphereIndexBuffer = nullptr;
    delete _markerQuadBuffer; _markerQuadBuffer = nullptr;
    delete _markerInstanceBuffer; _markerInstanceBuffer = nullptr;
    _markerInstanceBufferCapacity = 0;
    delete _starfieldVertexBuffer; _starfieldVertexBuffer = nullptr;
    delete _trackingLinePipeline; _trackingLinePipeline = nullptr;
    delete _trackingLineSrb; _trackingLineSrb = nullptr;
    delete _trackingLineUniformBuffer; _trackingLineUniformBuffer = nullptr;
    delete _trackingLineVertexBuffer; _trackingLineVertexBuffer = nullptr;
    _trackingLineVertexBufferCapacity = 0;
    _resourcesReady = false;
    _markersDirty = true;
}

void QRhiGlobe3DWidget::RebuildMarkerBuffer(QRhiResourceUpdateBatch* updates) {
    std::vector<MarkerInstance> instances;
    instances.reserve(_points.size() + _dxSpotPoints.size() + _digitalSpotPoints.size() + 1);

    for (const auto& p : _points) {
        QVector3D pos = LatLonToSpherePos(p.lat, p.lon, kMarkerRadius);
        instances.push_back({pos.x(), pos.y(), pos.z(), 0.227f, 0.843f, 0.816f, kQsoDotSize, kNoPulseSentinel});
    }
    for (const auto& s : _dxSpotPoints) {
        QVector3D pos = LatLonToSpherePos(s.lat, s.lon, kMarkerRadius);
        instances.push_back({pos.x(), pos.y(), pos.z(), 1.0f, 0.541f, 0.239f, kDxSpotDotSize, s.spawnTimeSecs});
    }
    // WSPR/FT8/FT4 decode spots - bright green, see kDigitalSpotDotSize's
    // own remarks for why a distinct color from DX spots' orange.
    for (const auto& s : _digitalSpotPoints) {
        QVector3D pos = LatLonToSpherePos(s.lat, s.lon, kMarkerRadius);
        instances.push_back({pos.x(), pos.y(), pos.z(), 0.302f, 0.953f, 0.396f, kDigitalSpotDotSize, s.spawnTimeSecs});
    }
    if (_hasHome) {
        QVector3D pos = LatLonToSpherePos(_homeLat, _homeLon, kMarkerRadius);
        instances.push_back({pos.x(), pos.y(), pos.z(), 1.0f, 0.788f, 0.227f, kHomeDotSize, kNoPulseSentinel});
    }
    _markerCount = static_cast<int>(instances.size());
    if (_markerCount > 0) {
        const quint32 byteSize = static_cast<quint32>(instances.size() * sizeof(MarkerInstance));
        if (!_markerInstanceBuffer || _markerInstanceBufferCapacity < byteSize) {
            delete _markerInstanceBuffer;
            _markerInstanceBufferCapacity = byteSize;
            _markerInstanceBuffer = rhi()->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, byteSize);
            _markerInstanceBuffer->create();
        }
        updates->updateDynamicBuffer(_markerInstanceBuffer, 0, byteSize, instances.data());
    }

    // Great-circle tracking lines to every live spot, 2026-09-09 (DX
    // spots), extended 2026-10-02 to also cover WSPR/FT8/FT4 decode
    // spots - see TrackingLineVertex's own remarks for the full
    // mechanism. Built here (not a separate function) since it depends on
    // the exact same _hasHome/_dxSpotPoints/_digitalSpotPoints inputs the
    // marker instances above just used.
    // vertex = (x,y,z, r,g,b, dist) - matches Globe3DWidget's own OpenGL
    // twin (globe_3d_widget.cpp) exactly, including the GL_LINES-style
    // "duplicate each interior point" layout (Lines topology here too,
    // not LineStrip - one flat draw() call for every spot's line at once,
    // same reasoning as that class's own remarks).
    std::vector<TrackingLineVertex> lineVertices;
    if (_hasHome) {
        // Factored out, 2026-10-02, so the WSPR/FT8/FT4 arcs below (added
        // for the Globe/Propagation Map spot-plotting feature) sample the
        // exact same great-circle curve as DX spots' own arcs instead of
        // a second hand-copied loop.
        auto appendArcTo = [&](double lat, double lon, float r, float g, float b) {
            QVector3D prevPos;
            float prevDist = 0.0f;
            float cumulativeDist = 0.0f;
            for (int i = 0; i <= kGlobeTrackingLineSegments; i++) {
                double frac = static_cast<double>(i) / kGlobeTrackingLineSegments;
                auto p = GreatCircleIntermediatePoint(_homeLat, _homeLon, lat, lon, frac);
                QVector3D pos = LatLonToSpherePos(p.lat, p.lon, kMarkerRadius);
                if (i > 0) {
                    cumulativeDist += (pos - prevPos).length();
                    lineVertices.push_back({prevPos.x(), prevPos.y(), prevPos.z(), r, g, b, prevDist});
                    lineVertices.push_back({pos.x(), pos.y(), pos.z(), r, g, b, cumulativeDist});
                }
                prevPos = pos;
                prevDist = cumulativeDist;
            }
        };
        lineVertices.reserve((_dxSpotPoints.size() + _digitalSpotPoints.size()) *
                              static_cast<size_t>(kGlobeTrackingLineSegments) * 2);
        for (const auto& s : _dxSpotPoints) appendArcTo(s.lat, s.lon, 1.0f, 0.788f, 0.227f);
        // Same bright green as the digital spot markers above.
        for (const auto& s : _digitalSpotPoints) appendArcTo(s.lat, s.lon, 0.302f, 0.953f, 0.396f);
    }
    _trackingLineVertexCount = static_cast<int>(lineVertices.size());
    if (_trackingLineVertexCount > 0) {
        const quint32 lineByteSize = static_cast<quint32>(lineVertices.size() * sizeof(TrackingLineVertex));
        if (!_trackingLineVertexBuffer || _trackingLineVertexBufferCapacity < lineByteSize) {
            delete _trackingLineVertexBuffer;
            _trackingLineVertexBufferCapacity = lineByteSize;
            _trackingLineVertexBuffer = rhi()->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, lineByteSize);
            _trackingLineVertexBuffer->create();
        }
        updates->updateDynamicBuffer(_trackingLineVertexBuffer, 0, lineByteSize, lineVertices.data());
    }
}

void QRhiGlobe3DWidget::render(QRhiCommandBuffer* cb) {
    QRhiRenderTarget* rt = renderTarget();
    if (!rt) return;

    QRhiResourceUpdateBatch* updates = rhi()->nextResourceUpdateBatch();
    if (_pendingInitUpdates) {
        updates->merge(_pendingInitUpdates);
        _pendingInitUpdates = nullptr;
    }
    if (_markersDirty) {
        RebuildMarkerBuffer(updates);
        _markersDirty = false;
    }

    // Every per-frame dynamic-buffer (UBO) upload for this frame is
    // computed and queued into THIS SAME batch, applied once via
    // beginPass()'s own resourceUpdates parameter below - QRhi forbids
    // QRhiCommandBuffer::resourceUpdate() once a pass has started
    // recording (Q_ASSERT(recordingPass == NoPass) in QRhiGles2::
    // resourceUpdate, confirmed directly against Qt's own qrhigles2.cpp;
    // this backend merely asserts on the misuse today, but Direct3D11/
    // Vulkan - Phase 5's actual goal - would hard-crash on it, since a
    // render pass is a real hardware boundary there, not just a deferred
    // command list). RenderStarfield/RenderGlobe/RenderMarkers below are
    // therefore pure draw calls once inside the pass - no resourceUpdate.
    float resolution[2] = {static_cast<float>(width()), static_cast<float>(height())};
    updates->updateDynamicBuffer(_starfieldUniformBuffer, 0, sizeof(resolution), resolution);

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
    QMatrix4x4 mvp = rhi()->clipSpaceCorrMatrix() * proj * view;
    _lastMvp = mvp;
    _lastCameraPos = cameraPos;

    if (_resourcesReady) {
        GlobeUboData globeUbo{};
        std::memcpy(globeUbo.mvp, mvp.constData(), sizeof(globeUbo.mvp));
        globeUbo.lightDir[0] = _lightDir.x(); globeUbo.lightDir[1] = _lightDir.y(); globeUbo.lightDir[2] = _lightDir.z();
        updates->updateDynamicBuffer(_globeUniformBuffer, 0, sizeof(globeUbo), &globeUbo);

        if (_markerCount > 0 && _markerInstanceBuffer) {
            // Camera-facing right/up vectors, computed on the CPU with the
            // exact same lookAt-basis formula QMatrix4x4::lookAt uses
            // internally (not derived by indexing the view matrix in-
            // shader) - see this class's own header remarks.
            QVector3D forward = (-cameraPos).normalized();
            QVector3D worldUp(0.0f, 1.0f, 0.0f);
            QVector3D right = QVector3D::crossProduct(forward, worldUp).normalized();
            QVector3D up = QVector3D::crossProduct(right, forward).normalized();

            MarkerUboData markerUbo{};
            std::memcpy(markerUbo.mvp, mvp.constData(), sizeof(markerUbo.mvp));
            markerUbo.cameraRight[0] = right.x(); markerUbo.cameraRight[1] = right.y(); markerUbo.cameraRight[2] = right.z();
            markerUbo.cameraUp[0] = up.x(); markerUbo.cameraUp[1] = up.y(); markerUbo.cameraUp[2] = up.z();
            markerUbo.misc[0] = static_cast<float>(_pulseClock.elapsed()) / 1000.0f;
            updates->updateDynamicBuffer(_markerUniformBuffer, 0, sizeof(markerUbo), &markerUbo);
        }

        if (_trackingLineVertexCount > 0 && _trackingLineVertexBuffer) {
            TrackingLineUboData trackingLineUbo{};
            std::memcpy(trackingLineUbo.mvp, mvp.constData(), sizeof(trackingLineUbo.mvp));
            trackingLineUbo.misc[0] = static_cast<float>(_pulseClock.elapsed()) / 1000.0f;
            updates->updateDynamicBuffer(_trackingLineUniformBuffer, 0, sizeof(trackingLineUbo), &trackingLineUbo);
        }
    }

    cb->beginPass(rt, QColor::fromRgbF(0.02f, 0.0f, 0.05f, 1.0f), {1.0f, 0}, updates);

    const QSize pixelSize = rt->pixelSize();
    cb->setViewport(QRhiViewport(0, 0, static_cast<float>(pixelSize.width()), static_cast<float>(pixelSize.height())));

    RenderStarfield(cb);
    if (_resourcesReady) {
        RenderGlobe(cb);
        RenderTrackingLines(cb); // before markers, same layering as Globe3DWidget's own OpenGL twin
        RenderMarkers(cb);
    }

    cb->endPass();
}

void QRhiGlobe3DWidget::RenderStarfield(QRhiCommandBuffer* cb) {
    if (!_starfieldPipeline) return;
    cb->setGraphicsPipeline(_starfieldPipeline);
    cb->setShaderResources(_starfieldSrb);
    const QRhiCommandBuffer::VertexInput vbinding(_starfieldVertexBuffer, 0);
    cb->setVertexInput(0, 1, &vbinding);
    cb->draw(4);
}

void QRhiGlobe3DWidget::RenderGlobe(QRhiCommandBuffer* cb) {
    if (!_globePipeline || _sphereIndexCount == 0) return;
    cb->setGraphicsPipeline(_globePipeline);
    cb->setShaderResources(_globeSrb);
    const QRhiCommandBuffer::VertexInput vbinding(_sphereVertexBuffer, 0);
    cb->setVertexInput(0, 1, &vbinding, _sphereIndexBuffer, 0, QRhiCommandBuffer::IndexUInt32);
    cb->drawIndexed(static_cast<quint32>(_sphereIndexCount));
}

void QRhiGlobe3DWidget::RenderMarkers(QRhiCommandBuffer* cb) {
    if (!_markerPipeline || _markerCount == 0 || !_markerInstanceBuffer) return;
    cb->setGraphicsPipeline(_markerPipeline);
    cb->setShaderResources(_markerSrb);
    const QRhiCommandBuffer::VertexInput vbindings[] = {
        {_markerQuadBuffer, 0},
        {_markerInstanceBuffer, 0},
    };
    cb->setVertexInput(0, 2, vbindings);
    cb->draw(4, static_cast<quint32>(_markerCount));
}

void QRhiGlobe3DWidget::RenderTrackingLines(QRhiCommandBuffer* cb) {
    if (!_trackingLinePipeline || _trackingLineVertexCount == 0 || !_trackingLineVertexBuffer) return;
    cb->setGraphicsPipeline(_trackingLinePipeline);
    cb->setShaderResources(_trackingLineSrb);
    const QRhiCommandBuffer::VertexInput vbinding(_trackingLineVertexBuffer, 0);
    cb->setVertexInput(0, 1, &vbinding);
    cb->draw(static_cast<quint32>(_trackingLineVertexCount));
}

void QRhiGlobe3DWidget::paintEvent(QPaintEvent* event) {
    QRhiWidget::paintEvent(event);

    // Flag+callsign labels - QPainter overlay on top of the already-
    // composited GPU frame. Unlike the OpenGL version's own paintGL, no
    // depth-test/blend GL-state juggling is needed here: QRhiWidget's
    // composition model renders the GPU frame to completion BEFORE
    // paintEvent's own QPainter pass runs, rather than interleaving into
    // a still-live 3D framebuffer the way QOpenGLWidget's paintGL did -
    // see this class's own header remarks (live-verified, not assumed).
    if (_dxSpotPoints.empty()) return;

    float yawRad = qDegreesToRadians(_yaw);
    float pitchRad = qDegreesToRadians(_pitch);
    QVector3D cameraPos(
        _distance * std::cos(pitchRad) * std::sin(yawRad), _distance * std::sin(pitchRad),
        _distance * std::cos(pitchRad) * std::cos(yawRad));

    QPainter painter(this);
    QFont font("Segoe UI Emoji");
    font.setPointSizeF(9.0);
    painter.setFont(font);
    QFontMetrics fm(font);
    QFont callsignFont("Courier", 9);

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
        if (prominence <= 0.0f) continue;

        QVector4D clip = _lastMvp * QVector4D(worldPos, 1.0f);
        if (clip.w() <= 0.0f) continue;
        float ndcX = clip.x() / clip.w();
        float ndcY = clip.y() / clip.w();
        float screenX = (ndcX * 0.5f + 0.5f) * static_cast<float>(width());
        float screenY = (1.0f - (ndcY * 0.5f + 0.5f)) * static_cast<float>(height());

        QPointF labelPos(screenX + kDxSpotDotSize * 0.5f + 3, screenY - kDxSpotDotSize * 0.5f - 2);
        QRectF textRect = QRectF(fm.boundingRect(s.label)).translated(labelPos);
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
        if (overlaps) continue;
        placedRects.push_back(padded);

        painter.setFont(font);
        painter.drawText(c.pos, c.spot->flag);
        qreal flagAdvance = c.spot->flag.isEmpty() ? 0.0 : fm.horizontalAdvance(c.spot->flag);
        painter.setFont(callsignFont);
        painter.setPen(QColor("#39ff14"));
        painter.drawText(c.pos + QPointF(flagAdvance, 0), QString::fromStdString(c.spot->call));
    }
}

int QRhiGlobe3DWidget::HitTestDxSpot(const QPoint& pos) const {
    int best = -1;
    float bestDist = kSpotHitRadiusPx;
    for (size_t i = 0; i < _dxSpotPoints.size(); i++) {
        QVector3D worldPos = LatLonToSpherePos(_dxSpotPoints[i].lat, _dxSpotPoints[i].lon, kMarkerRadius);
        if (QVector3D::dotProduct(worldPos, _lastCameraPos) <= 0.0f) continue;

        QVector4D clip = _lastMvp * QVector4D(worldPos, 1.0f);
        if (clip.w() <= 0.0f) continue;
        float ndcX = clip.x() / clip.w();
        float ndcY = clip.y() / clip.w();
        float screenX = (ndcX * 0.5f + 0.5f) * static_cast<float>(width());
        float screenY = (1.0f - (ndcY * 0.5f + 0.5f)) * static_cast<float>(height());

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

void QRhiGlobe3DWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        _dragging = true;
        _lastMousePos = event->pos();
        _pressPos = event->pos();
    }
}

void QRhiGlobe3DWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!_dragging) return;
    QPoint delta = event->pos() - _lastMousePos;
    _lastMousePos = event->pos();
    _yaw -= static_cast<float>(delta.x()) * 0.4f;
    _pitch = std::clamp(_pitch + static_cast<float>(delta.y()) * 0.4f, -89.0f, 89.0f);
    update();
}

void QRhiGlobe3DWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    _dragging = false;

    QPoint moved = event->pos() - _pressPos;
    if (std::sqrt(static_cast<float>(moved.x() * moved.x() + moved.y() * moved.y())) > kClickMoveTolerancePx) return;

    int idx = HitTestDxSpot(event->pos());
    if (idx < 0) return;
    const DxSpotPoint& s = _dxSpotPoints[static_cast<size_t>(idx)];
    emit SpotClicked(s.freqKhz, QString::fromStdString(s.mode));
}

void QRhiGlobe3DWidget::wheelEvent(QWheelEvent* event) {
    float steps = static_cast<float>(event->angleDelta().y()) / 120.0f;
    _distance = std::clamp(_distance - steps * 0.2f, 1.4f, 8.0f);
    update();
}

} // namespace hl2::gui
