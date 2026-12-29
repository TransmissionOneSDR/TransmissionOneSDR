#pragma once

#include <QColor>

#include <vector>
#include <QRhiWidget>
#include <rhi/qrhi.h>

#include "gpu_renderer_backend.hpp"
#include "waterfall_3d_render_utils.hpp"

namespace hl2::gui {

// QRhi port of Waterfall3DWidget - QRhi rewrite Phase 3 (see the project's
// own plan file this session worked from, and
// a project note
// for why this uses QRhiWidget::Api::OpenGL, not Direct3D11, same reasoning
// as Phase 2's QRhiSpectrumRenderer - a QRhiWidget can't use a different
// graphics API than whatever QOpenGLWidget-based widgets already exist in
// the same top-level window (MainWindow) have committed that window's
// compositor to.
//
// Same public API and same picture as the OpenGL version: the Holographic view and its Dots variant.
class QRhiWaterfall3DWidget : public QRhiWidget {
    Q_OBJECT

public:
    // backend: which native graphics API to render with - see
    // gpu_renderer_backend.hpp's own remarks.
    explicit QRhiWaterfall3DWidget(QWidget* parent = nullptr, GpuRendererBackend backend = GpuRendererBackend::OpenGL);
    ~QRhiWaterfall3DWidget() override;

    void PushRow(const std::vector<float>& row);
    /// A new range recolours (and so reshapes) the whole terrain at once, not only the rows still to come.
    void SetDbRange(float minDb, float maxDb);
    [[nodiscard]] float MinDb() const { return _minDb; }
    [[nodiscard]] float MaxDb() const { return _maxDb; }
    [[nodiscard]] Waterfall3DCamera Camera() const { return _camera; }
    // This instance draws RX2: colour rows from RX2's own "3D Terrain Gradient" (qApp properties
    // Waterfall3DGradientSelectedIdRx2/Waterfall3DGradientPresetRx2) instead of RX1's. 2026-09-24 (user: RX2 gets
    // its own 3D terrain, separate from RX1). Set once at construction; rows pushed from then on use it.
    void SetIsRx2(bool rx2) { _isRx2 = rx2; }
    void SetOpacity(float opacity) {
        _opacity = std::clamp(opacity, 0.0f, 1.0f);
        update();
    }
    void SetQuality(Waterfall3DQuality quality);
    void SetHistoryDepthRows(int rows);
    void SetCamera(Waterfall3DCamera camera) {
        _camera = camera;
        update();
    }
    void SetMeshStyle(Waterfall3DMeshStyle style) {
        _meshStyle = style;
        update();
    }
    void SetSmoothingEnabled(bool enabled) { _smoothingEnabled = enabled; }
    // Floor lift brings weak signals up out of the noise; haze fades the far rows. Both 0..1.
    void SetFloorLift(float lift) {
        _floorLift = std::clamp(lift, 0.0f, 1.0f);
        update();
    }
    // The colour of the side walls (the receiver's accent colour).
    void SetGridColour(const QColor& colour) {
        _gridColour = colour;
        update();
    }
    // The two side walls (and so their dB figures, which the main window hides with them) can be switched off.
    void SetShowWalls(bool show) {
        _showWalls = show;
        update();
    }
    void SetHaze(float haze) {
        _haze = std::clamp(haze, 0.0f, 1.0f);
        update();
    }
    // Terrain gain - QRhi twin of Waterfall3DWidget::SetHeightScale, see
    // its own remarks. Was a hardcoded 0.55f in render()'s own uboData.params[0].
    void SetHeightScale(float scale) {
        _heightScale = std::clamp(scale, 0.05f, 3.0f);
        update();
    }

    QSize sizeHint() const override { return QSize(800, 300); }

protected:
    void initialize(QRhiCommandBuffer* cb) override;
    void render(QRhiCommandBuffer* cb) override;
    void releaseResources() override;

private:
    void CompileResources();
    // (Re)builds the line buffer for the
    // current quality and view width into updates - only ever called from
    // render() (via the _meshDirty flag), never directly from SetQuality,
    // since building/uploading QRhi buffers needs rhi(), which is only
    // safe to call from initialize()/render() - see SetQuality's own
    // remarks.
    void BuildMeshGeometry(QRhiResourceUpdateBatch* updates);
    void RenderTerrain(QRhiCommandBuffer* cb);

    static constexpr int kTextureCols = 512;
    static constexpr int kTextureRows = 512;
    static constexpr int kMinHistoryRows = 32;

    QRhiBuffer* _terrainUniformBuffer = nullptr; // see TerrainUboData
    QRhiShaderResourceBindings* _terrainSrb = nullptr;
    QRhiTexture* _historyTexture = nullptr;
    QRhiTexture* _spareTexture = nullptr;   // render()'s stop-over while scrolling
    QRhiSampler* _historySampler = nullptr;
    QRhiGraphicsPipeline* _hologramPipeline = nullptr; // lines, additive, no depth test
    QRhiBuffer* _hologramVertexBuffer = nullptr;       // HologramVertices
    int _hologramVertexCount = 0;
    int _hologramBuiltWidth = 0;                        // the view width (pixels) the streaks were spaced for
    Waterfall3DMeshStyle _builtStyle = Waterfall3DMeshStyle::Holographic;   // the style the line list was made for
    float _floorLift = 0.0f;
    float _haze = 0.55f;
    QColor _gridColour{0xe8, 0x70, 0x3a};
    bool _showWalls = true;

    // Set by the constructor and every SetQuality call; consumed (mesh
    // buffers rebuilt) at the start of the next render(). See
    // BuildMeshGeometry's own remarks for why this can't happen eagerly.
    bool _meshDirty = true;

    // One-time initial texture/static-buffer uploads queued during
    // CompileResources() (construction has no QRhiCommandBuffer to apply
    // them through immediately) - merged into the very first render()
    // call's own update batch, then cleared.
    QRhiResourceUpdateBatch* _pendingInitTextureUpdates = nullptr;

    // Rows PushRow has queued since the last render() - each one becomes a
    // real GPU texture-scroll (copyTexture to the spare texture and back,
    // shifted by one row) + a one-row upload, applied in order
    // at the start of the next render() so multiple rows queued between
    // frames still scroll correctly. Deferred for the same reason mesh
    // rebuilds are - PushRow can be called at arbitrary times (the app's
    // real-time meter tick), not just from within render(), and rhi() is
    // only safe to call from initialize()/render().
    std::vector<std::vector<uint8_t>> _pendingRows;
    bool _recolorPending = false;   // the range changed: render() uploads the whole history again

    Waterfall3DQuality _quality = Waterfall3DQuality::Medium;
    int _meshRows = 96;

    int _historyDepthRows = 150;
    Waterfall3DMeshStyle _meshStyle = Waterfall3DMeshStyle::Holographic;
    Waterfall3DCamera _camera = Waterfall3DCamera::Angled;
    bool _smoothingEnabled = false;
    float _heightScale = 0.55f; // see SetHeightScale's own remarks

    bool _isRx2 = false; // see SetIsRx2
    float _opacity = 1.0f;

    Waterfall3DHistory _history{kTextureCols, kTextureRows};
    float _minDb = -140.0f;
    float _maxDb = -80.0f;
};

} // namespace hl2::gui
