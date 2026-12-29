#pragma once

#include <QColor>

#include <algorithm>
#include <vector>

#include <QOpenGLBuffer>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>

#include "waterfall_3d_render_utils.hpp"

namespace hl2::gui {

// 3D waterfall, opt-in (2026-08-24). Since 2026-12-04 it draws only the see-through Holographic view and its Dots variant
// (see Waterfall3DMeshStyle): lines on black, placed by the vertex shader from a history texture that scrolls on the GPU.
// Plain QOpenGLWidget with #version 330 core shaders.
class Waterfall3DWidget : public QOpenGLWidget {
    Q_OBJECT

public:
    explicit Waterfall3DWidget(QWidget* parent = nullptr);
    ~Waterfall3DWidget() override;

    // Same per-column dB values WaterfallWidget::PushRow already receives
    // (main_window.cpp's own OnMeterTimerTick feeds both the same data) -
    // any length is fine, resampled to this class's own fixed texture
    // width.
    void PushRow(const std::vector<float>& row);

    // Same real range meaning as WaterfallWidget's own SetDbRange.
    /// A new range recolours (and so reshapes) the whole terrain at once, not only the rows still to come.
    void SetDbRange(float minDb, float maxDb);
    [[nodiscard]] float MinDb() const { return _minDb; }
    [[nodiscard]] float MaxDb() const { return _maxDb; }
    [[nodiscard]] Waterfall3DCamera Camera() const { return _camera; }

    // This instance draws RX2: colour rows from RX2's own "3D Terrain Gradient" (qApp properties
    // Waterfall3DGradientSelectedIdRx2/Waterfall3DGradientPresetRx2) instead of RX1's. 2026-09-24 (user: RX2 gets
    // its own 3D terrain, separate from RX1). Set once at construction; rows pushed from then on use it.
    void SetIsRx2(bool rx2) { _isRx2 = rx2; }

    // 0.0 (nothing drawn, black) to 1.0.
    void SetOpacity(float opacity) {
        _opacity = std::clamp(opacity, 0.0f, 1.0f);
        update();
    }

    // How many rows of history and streaks are drawn. Safe before initializeGL has run.
    void SetQuality(Waterfall3DQuality quality);

    // History depth, 2026-08-31 (user: "longer scroll-back history") - how
    // many of the history texture's own rows the mesh's far edge reaches
    // back over, in [kMinHistoryRows, kTextureRows]. Deliberately does NOT
    // touch the texture or mesh buffers at all (see this widget's own
    // remarks on rowFraction) - just changes how much of the
    // already-populated texture paintGL samples each frame, so this is
    // cheap enough to drive from a live slider/spinbox with no
    // makeCurrent() round-trip needed.
    void SetHistoryDepthRows(int rows);

    // Camera preset (2026-10-17): Angled / Raised / Overhead, see Waterfall3DCamera.
    void SetCamera(Waterfall3DCamera camera) {
        _camera = camera;
        update();
    }

    void SetMeshStyle(Waterfall3DMeshStyle style) {
        _meshStyle = style;
        update();
    }

    // Terrain gain: how tall the streaks are, independent of the dB range.
    void SetHeightScale(float scale) {
        _heightScale = std::clamp(scale, 0.05f, 3.0f);
        update();
    }

    // Row smoothing, 2026-08-31 (user: "adjustable mesh density/
    // smoothing") - a small box blur applied to each incoming row's
    // per-column dB values before they're color-mapped and written into
    // the history texture (SmoothRowValues, waterfall_3d_render_utils.hpp)
    // - softens single-column noise spikes.
    // Only affects rows pushed AFTER this is set, same as every other
    // "affects new data going forward" precedent in this class (SetDbRange
    // included).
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

    QSize sizeHint() const override { return QSize(800, 300); }

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

private:
    void ReleaseGl();   // everything initializeGL made, while its context still exists
    void CompileShaders();
    void SetupMesh();

    // Texture capacity - fixed and generous regardless of the user's own
    // History Depth setting (SetHistoryDepthRows) or Quality preset
    // (SetQuality); those only change how much of this fixed buffer the
    // MESH samples/spans, never its own allocation. kTextureRows bumped
    // 256 -> 512, 2026-08-31 (user: "longer scroll-back history") - real
    // headroom for a deep history view; still trivial GPU memory (512x512
    // RGBA8 = 1MB).
    static constexpr int kTextureCols = 512;
    static constexpr int kTextureRows = 512;
    static constexpr int kMinHistoryRows = 32;

    QOpenGLShaderProgram* _terrainProgram = nullptr;
    QOpenGLTexture* _historyTexture = nullptr; // RGBA8, row 0 = newest, scrolls toward higher rows
    QOpenGLTexture* _spareTexture = nullptr;   // PushRow's stop-over while scrolling
    QOpenGLBuffer _hologramBuffer{QOpenGLBuffer::VertexBuffer}; // HologramVertices
    QOpenGLVertexArrayObject _hologramVAO;
    int _hologramVertexCount = 0;
    int _hologramBuiltWidth = 0;   // the view width (pixels) the streaks were spaced for
    Waterfall3DMeshStyle _builtStyle = Waterfall3DMeshStyle::Holographic;   // the style the line list was made for
    float _floorLift = 0.0f;
    float _haze = 0.55f;
    QColor _gridColour{0xe8, 0x70, 0x3a};
    bool _showWalls = true;

    // From ResolveMeshDimensions(_quality): how many rows of history are drawn.
    Waterfall3DQuality _quality = Waterfall3DQuality::Medium;
    int _meshRows = 96;
    bool _glInitialized = false;
    bool _textureStale = false;   // rows kept in _history while hidden, not yet in the texture

    int _historyDepthRows = 150; // how many texture rows the mesh's far edge spans - see SetHistoryDepthRows's own remarks
    Waterfall3DMeshStyle _meshStyle = Waterfall3DMeshStyle::Holographic;
    Waterfall3DCamera _camera = Waterfall3DCamera::Angled;
    bool _smoothingEnabled = false;
    float _heightScale = 0.55f; // see SetHeightScale's own remarks - was paintGL's hardcoded uniform value

    bool _isRx2 = false; // see SetIsRx2
    float _opacity = 1.0f;

    Waterfall3DHistory _history{kTextureCols, kTextureRows};
    float _minDb = -140.0f;
    float _maxDb = -80.0f;
};

} // namespace hl2::gui
