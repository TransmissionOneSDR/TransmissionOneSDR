#pragma once

#include <chrono>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <QElapsedTimer>
#include <QMatrix4x4>
#include <QPoint>
#include <QRhiWidget>
#include <QVector3D>
#include <rhi/qrhi.h>

#include "gpu_renderer_backend.hpp"
#include "hl2/dxcluster/spot_parser.hpp"
#include "hl2/logbook/qso_repository.hpp"

class QMouseEvent;
class QWheelEvent;
class QTimer;

namespace hl2::gui {

class DxClusterPanel;

// QRhi port of Globe3DWidget - QRhi rewrite Phase 4 (see the project's own
// plan file this session worked from). Same public API and same visual
// output as the OpenGL version's textured sphere/marker/starfield
// rendering, using QRhiWidget::Api::OpenGL - same reasoning as Phases 2-3
// (a project note).
//
// The `gl_PointSize`/gl_PointCoord point-sprite marker technique has no
// QRhi equivalent (no backend besides desktop GL supports variable-size
// point sprites the same way) - replaced with INSTANCED BILLBOARD QUADS: a
// static 4-corner unit quad (binding 0, per-vertex) combined with the
// existing per-marker data (binding 1, now PER-INSTANCE instead of
// per-vertex - no change to how RebuildMarkerBuffer builds it). The vertex
// shader computes camera-facing right/up vectors (passed as uniforms,
// computed on the CPU with the identical lookAt-basis formula
// QMatrix4x4::lookAt uses internally, not derived by indexing the view
// matrix in-shader) and offsets each instance's quad corner by
// `quadCorner * (size+pulseSize) * {cameraRight,cameraUp}` - the exact
// same pulse-size formula as the original, just applied to a billboard
// scale instead of gl_PointSize.
//
// Also the first widget in this app to be BOTH a QRhiWidget AND stacked
// (QStackedLayout::StackAll + QGraphicsOpacityEffect) over another widget
// for a translucent overlay - see main_window.cpp's own
// _waterfallOverlayContainer wiring. Verified live that this composition
// still works correctly with a QRhiWidget in place of the QOpenGLWidget it
// replaces - not assumed from API docs (see the project's own "verify,
// don't guess" standing practice).
class QRhiGlobe3DWidget : public QRhiWidget {
    Q_OBJECT

public:
    // backend: which native graphics API to render with - see
    // gpu_renderer_backend.hpp's own remarks.
    explicit QRhiGlobe3DWidget(QWidget* parent = nullptr, GpuRendererBackend backend = GpuRendererBackend::OpenGL);
    ~QRhiGlobe3DWidget() override;

    void SetRepo(hl2::logbook::QsoRepository* repo);
    void SetLogKey(const std::string& logKey);
    void Refresh();
    void SetDxClusterPanel(DxClusterPanel* panel);
    /// Real per-band DX-spot filtering, 2026-09-10 - same contract as
    /// CoverageMapWidget::SetTunedBand/Globe3DWidget::SetTunedBand (see
    /// that method's own remarks).
    void SetTunedBand(const std::string& band);
    void SetAutoRotateSpeed(float degPerTick) { _autoRotateDegPerTick = degPerTick; }

    // Plots one WSPR/FT8/FT4 decode as a marker + great-circle line from
    // home (see DigitalSpotPoint's own remarks). A no-op if `locator`
    // isn't a valid Maidenhead locator (MaidenheadToLatLon returns
    // nullopt) - callers don't need to pre-validate (e.g. an FT8 decode's
    // gridOrReport field is often a signal report like "-10", not a grid;
    // this just silently skips those rather than the caller needing to
    // know the difference).
    void AddDigitalSpot(const QString& call, const QString& locator, const QString& mode);

    QSize sizeHint() const override { return QSize(800, 600); }

signals:
    void SpotClicked(double freqKhz, const QString& mode);

protected:
    void initialize(QRhiCommandBuffer* cb) override;
    void render(QRhiCommandBuffer* cb) override;
    void releaseResources() override;

    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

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
        QString label;
        float spawnTimeSecs = 0.0f;
        QString flag;
    };

    // WSPR/FT8/FT4 decode spots, 2026-10-02 (user: "Plotting decoded spots
    // as arcs/lines from your grid square to the decoded station's grid -
    // like wsprnet.org's own map"). Deliberately a separate list/color
    // from _dxSpotPoints rather than folded into it: these are stations
    // THIS radio itself decoded (via a real Maidenhead locator from the
    // decode), not third-party spot reports of some other station, and
    // the two are worth being able to tell apart on sight. Positioned by
    // MaidenheadToLatLon(locator) (radio_constants.hpp) - real decode-
    // precision grid-square math - rather than DxSpotPoint's own
    // DXCC-prefix LookupLatLon(call) approximation, since a WSPR/FT8
    // decode actually carries a locator, unlike a DX cluster spot line.
    struct DigitalSpotPoint {
        std::string call;
        std::string mode; // "FT8" / "FT4" / "WSPR"
        double lat = 0.0;
        double lon = 0.0;
        QString label;
        float spawnTimeSecs = 0.0f;
    };

    struct SphereVertex { float x, y, z, nx, ny, nz, u, v; };
    struct MarkerInstance { float x, y, z, r, g, b, size, spawnTime; };
    /// Great-circle tracking lines, 2026-09-09 - see Globe3DWidget's own
    /// header remarks (globe_3d_widget.hpp, _trackingLineProgram) for the
    /// full user-facing story; dist is real 3D chord-length-accumulated
    /// distance from the home end, NOT a normalized fraction - see that
    /// class's own RebuildMarkerBuffer remarks for why.
    struct TrackingLineVertex { float x, y, z, r, g, b, dist; };

    void CompileResources();
    void BuildSphereMesh(QRhiResourceUpdateBatch* updates);
    // (Re)builds the CPU-side marker vertex array from _points/
    // _dxSpotPoints/_hasHome and queues the GPU upload - only called from
    // render() (via _markersDirty), never directly from Refresh()/
    // RebuildDxSpots(), since rhi() is only safe to call from
    // initialize()/render() - see those methods' own remarks. Also
    // (re)builds the tracking-line vertex buffer alongside it, 2026-09-09
    // - same _hasHome/_dxSpotPoints inputs, same dirty-flag timing.
    void RebuildMarkerBuffer(QRhiResourceUpdateBatch* updates);
    void RebuildDxSpots();
    // Lazily constructs _pulseAnimTimer (checking BOTH _dxSpotPoints and
    // _digitalSpotPoints for anything still within its pulse-in window)
    // and starts it if not already running - shared by RebuildDxSpots and
    // AddDigitalSpot rather than each keeping its own separate timer/
    // lambda, since both lists' pulse animation is driven by the same
    // repaint cadence.
    void EnsurePulseAnimRunning();
    [[nodiscard]] int HitTestDxSpot(const QPoint& pos) const;
    void RenderStarfield(QRhiCommandBuffer* cb);
    void RenderGlobe(QRhiCommandBuffer* cb);
    void RenderMarkers(QRhiCommandBuffer* cb);
    void RenderTrackingLines(QRhiCommandBuffer* cb);

    static constexpr int kLatSegments = 48;
    static constexpr int kLonSegments = 96;

    QRhiBuffer* _globeUniformBuffer = nullptr; // mvp + lightDir
    QRhiBuffer* _markerUniformBuffer = nullptr; // mvp + cameraRight + cameraUp + currentTime
    QRhiBuffer* _starfieldUniformBuffer = nullptr; // resolution
    QRhiShaderResourceBindings* _globeSrb = nullptr;
    QRhiShaderResourceBindings* _markerSrb = nullptr;
    QRhiShaderResourceBindings* _starfieldSrb = nullptr;
    QRhiGraphicsPipeline* _globePipeline = nullptr;
    QRhiGraphicsPipeline* _markerPipeline = nullptr;
    QRhiGraphicsPipeline* _starfieldPipeline = nullptr;
    QRhiTexture* _terrainTexture = nullptr;
    QRhiSampler* _terrainSampler = nullptr;
    QRhiBuffer* _sphereVertexBuffer = nullptr;
    QRhiBuffer* _sphereIndexBuffer = nullptr;
    int _sphereIndexCount = 0;
    QRhiBuffer* _markerQuadBuffer = nullptr; // static 4-corner unit quad, per-vertex
    QRhiBuffer* _markerInstanceBuffer = nullptr; // per-marker data, per-instance
    quint32 _markerInstanceBufferCapacity = 0;
    int _markerCount = 0;

    // Great-circle tracking lines, 2026-09-09 - see TrackingLineVertex's
    // own remarks. Plain (non-instanced) vertex buffer, GL_LINES-
    // equivalent topology - simpler than the marker pipeline since there's
    // no billboard-quad expansion needed.
    QRhiBuffer* _trackingLineUniformBuffer = nullptr; // mvp + currentTime
    QRhiShaderResourceBindings* _trackingLineSrb = nullptr;
    QRhiGraphicsPipeline* _trackingLinePipeline = nullptr;
    QRhiBuffer* _trackingLineVertexBuffer = nullptr;
    quint32 _trackingLineVertexBufferCapacity = 0;
    int _trackingLineVertexCount = 0;
    QRhiBuffer* _starfieldVertexBuffer = nullptr;

    bool _resourcesReady = false; // sphere mesh/texture built - guards the first render() only, mirrors _glReady's own role
    bool _markersDirty = true; // rebuilt at the start of the next render()
    QRhiResourceUpdateBatch* _pendingInitUpdates = nullptr;

    float _yaw = 20.0f;
    float _pitch = 15.0f;
    float _distance = 3.0f;
    bool _dragging = false;
    QPoint _lastMousePos;
    QPoint _pressPos;

    QTimer* _autoRotateTimer = nullptr;
    float _autoRotateDegPerTick = 0.08f;

    // Grayline (2026-10-03, user: "the day/night terminator line drawn
    // on the globe") - the globe's own sphere shader (globe_sphere.frag)
    // already does real Lambertian diffuse shading against `lightDir`
    // (0.16 ambient floor + up to 0.92 more from the dot product), it was
    // just pointed at a fixed, arbitrary direction rather than the real
    // sun - pointing it at the real subsolar point instead turns that
    // SAME existing shading into a genuine, moving day/night terminator
    // for free, no new shader or geometry needed. Recomputed on a timer
    // (the sun's own position barely moves minute to minute - no need to
    // recompute every render() call) rather than inline in render().
    void UpdateLightDirForNow();
    QTimer* _lightDirTimer = nullptr;
    QVector3D _lightDir = QVector3D(0.4f, 0.55f, 0.72f).normalized(); // the old fixed value, until the first real computation lands

    QMatrix4x4 _lastMvp;
    QVector3D _lastCameraPos;

    hl2::logbook::QsoRepository* _repo = nullptr;
    std::string _logKey = "ham";
    std::string _tunedBand; // empty = no extra narrowing beyond _logKey's own ham/11m split - see SetTunedBand's own remarks
    std::vector<WorkedPoint> _points;
    std::unordered_map<std::string, std::pair<double, double>> _latLonCache;
    bool _hasHome = false;
    double _homeLat = 0.0;
    double _homeLon = 0.0;

    DxClusterPanel* _dxClusterPanel = nullptr;
    QTimer* _dxSpotRefreshTimer = nullptr;
    std::vector<DxSpotPoint> _dxSpotPoints;
    std::unordered_map<std::string, float> _spotFirstSeenAt;
    QElapsedTimer _pulseClock;
    QTimer* _pulseAnimTimer = nullptr;

    // WSPR/FT8/FT4 decode spots - see DigitalSpotPoint's own remarks and
    // AddDigitalSpot's own .cpp remarks for the age-based pruning this
    // list gets (there's no "spot expired" event to react to the way
    // RebuildDxSpots gets one from DxClusterPanel's own pruning, so
    // AddDigitalSpot prunes itself on every call instead).
    std::vector<DigitalSpotPoint> _digitalSpotPoints;
};

} // namespace hl2::gui
