#pragma once

#include <chrono>
#include <optional>
#include <vector>
#include <QColor>
#include <QCoreApplication>
#include <QFont>
#include <QImage>
#include <QRhiWidget>
#include <QTimer>
#include <QVariant>
#include <memory>
#include <rhi/qrhi.h>

#include "gpu_renderer_backend.hpp"
#include "spectrum_spot.hpp"
#include "video_background.hpp"

class QGestureEvent;
class QPinchGesture;
class QPainter;

namespace hl2::gui {

// QRhi (backend-agnostic: D3D11/D3D12/Vulkan/Metal/OpenGL) port of
// OpenGLSpectrumRenderer, 2026-09-03 - QRhi rewrite Phase 2 (see the
// project's own plan file this session worked from). Same public API and
// same visual output as the OpenGL version's trace/grid/tuning-line
// rendering - deliberately does NOT port OpenGLSpectrumRenderer's
// RenderWaterfall()/_waterfallTexture/_gradientLUT/compute-shader
// machinery, which was already confirmed dead code there (the real 2D
// waterfall is the separate QPainter WaterfallWidget) - see that class's
// own paintGL remarks for the 2026-08-15 change that made it dead.
//
// Every draw (trace fill/line, peak hold, noise floor, grid, tuning line,
// RX/TX passband shading) shares ONE shader pair (position + per-vertex
// color, spectrum_shape.vert/.frag) across 3 QRhiGraphicsPipeline objects
// that differ only in primitive topology (TriangleStrip/Lines/LineStrip -
// NOT TriangleFan, which QRhi exposes as a Topology enumerator but
// Direct3D11 cannot actually render, see _pipelineTriangleStrip's own
// remarks) - the OpenGL version's separate _traceProgram/
// _gridProgram distinction doesn't need to survive the port since
// _gridProgram's "uniform lineColor" is just as easily baked into
// per-vertex color like _traceProgram already does, avoiding a second
// shader and the dynamic-uniform-offset machinery a real varying-uniform
// pipeline would otherwise need.
class QRhiSpectrumRenderer : public QRhiWidget, public SpotSource {
    Q_OBJECT

public:
    // backend: which native graphics API to render with - see
    // gpu_renderer_backend.hpp's own remarks. QRhiWidget::Api is set once
    // here, in the constructor, before the widget is ever shown/rendered;
    // it cannot be changed later without destroying and recreating the
    // widget.
    explicit QRhiSpectrumRenderer(QWidget* parent = nullptr, GpuRendererBackend backend = GpuRendererBackend::OpenGL);
    ~QRhiSpectrumRenderer() override;

    void SetPixels(const std::vector<float>& pixels);

    // Kept for API compatibility with OpenGLSpectrumRenderer/main_window.cpp
    // call sites - a no-op here. See this class's own header remarks: the
    // waterfall-texture-scroll machinery PushRow fed was already dead code
    // in the OpenGL version (the real 2D waterfall is WaterfallWidget), so
    // dropping its real effect changes nothing observable.
    void PushRow(const std::vector<float>& row) { Q_UNUSED(row); }

    void SetFrequencyRange(double minHz, double maxHz, double tunedHz);
    void SetTxFilterEdges(double lowOffsetHz, double highOffsetHz, bool visible);
    void SetRxFilterEdges(double lowOffsetHz, double highOffsetHz, bool visible);
    void SetBaseStepHz(double hz) { _baseStepHz = hz; }

    void SetUltraQuality(bool enabled) { _ultraQuality = enabled; }

    // Kept for API compatibility - see PushRow's own remarks, same
    // reasoning (only ever fed the dead waterfall path).
    void SetWaterfallAgcEnabled(bool enabled) { Q_UNUSED(enabled); }
    void SetWaterfallAgcLevel(int level) { Q_UNUSED(level); }
    void SetWaterfallGradientPreset(const QString& preset) { Q_UNUSED(preset); }
    void SetIsRx2(bool rx2) { _isRx2 = rx2; update(); } // RX2 reads its own bandwidth-bar color/opacity settings
    void SetWaterfallRulerLabelsEnabled(bool enabled) { _waterfallRulerLabelsEnabled = enabled; update(); }

    QSize sizeHint() const override { return QSize(800, 300); }

    [[nodiscard]] float MinDb() const { return _minDb; }
    [[nodiscard]] float MaxDb() const { return _maxDb; }
    void SetDbRange(float minDb, float maxDb) {
        _minDb = minDb;
        _maxDb = maxDb;
        update();
    }
    void SetWaterfallDbRange(float minDb, float maxDb) { Q_UNUSED(minDb); Q_UNUSED(maxDb); }

    void SetPeakHoldEnabled(bool enabled);
    void SetPeakHoldParams(double hangTimeSeconds, double dropRateDbPerSec) {
        _peakHoldHangTimeSeconds = hangTimeSeconds;
        _peakHoldDropRateDbPerSec = dropRateDbPerSec;
    }

    void SetNoiseFloorEnabled(bool enabled) {
        _noiseFloorEnabled = enabled;
        update();
    }
    void SetNoiseFloorLevel(double dbValue) {
        _noiseFloorDb = dbValue;
        if (_noiseFloorEnabled) update();
    }

    void SetDxSpots(const std::vector<SpectrumSpot>& spots) {
        _dxSpots = spots;
        update();
    }

    /// Digital-mode (FT8/FT4/WSPR) decode markers - see
    /// SpectrumWidget::SetDigitalSpots's own remarks (spectrum_widget.hpp).
    void SetDigitalSpots(const std::vector<SpectrumSpot>& spots) {
        _digitalSpots = spots;
        update();
    }

signals:
    void TuneRequested(double fractionX);
    void SpotTuneRequested(double freqHz);
    /// The left button is being dragged up or down: slide the level scale. `dyPixels` is measured from the press (down is positive); `begin` marks the first call of a drag.
    void ScaleDragged(int dyPixels, bool begin);
    void FrequencyStepRequested(int numSteps, double stepHz);
    void PinchZoomPanRequested(double zoomDelta, double panDeltaFraction);
    void NoiseFloorDragged(double dbValue);

protected:
    void initialize(QRhiCommandBuffer* cb) override;
    void render(QRhiCommandBuffer* cb) override;
    void releaseResources() override;

    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    bool event(QEvent* event) override;

private:
    // One (position, color) vertex - 2 floats + 4 floats, matches the
    // OpenGL version's own trace/grid vertex layouts exactly (see
    // RenderSpectrum/RenderGrid's own remarks, opengl_spectrum_renderer.cpp).
    struct ShapeVertex {
        float x, y;
        float r, g, b, a;
    };

    // A single reusable (pipeline-topology, GPU buffer) pair - EnsureBuffer
    // grows the QRhiBuffer on demand, PrepareShape uploads + queues a draw.
    struct DynamicShape {
        QRhiBuffer* buffer = nullptr;
        quint32 capacityBytes = 0;
    };

    // One already-uploaded shape awaiting its actual draw call - see
    // PrepareShape/IssueQueuedDraws's own remarks for why this two-phase
    // split exists (QRhi forbids QRhiCommandBuffer::resourceUpdate() once
    // beginPass() has started recording a pass).
    struct QueuedDraw {
        QRhiBuffer* buffer;
        quint32 vertexCount;
        QRhiGraphicsPipeline* pipeline;
        // First vertex within `buffer` to start drawing from - defaulted
        // so every EXISTING 3-field aggregate-init call site
        // (`drawList.push_back({buffer, count, pipeline})`) keeps compiling
        // unchanged. Lets multiple bands of one combined buffer (see the
        // per-column multi-stop spectrum fill, RenderSpectrum's own
        // remarks) each get their own draw call without needing a separate
        // QRhiBuffer per band.
        quint32 firstVertex = 0;
        // True for the background picture/video quad: drawn with _imagePipeline and _imageSrb instead of the shared shape pair.
        bool isImage = false;
    };

    void CompilePipelines(QRhiCommandBuffer* cb);
    void EnsureBuffer(DynamicShape& shape, quint32 requiredBytes);
    // Uploads verts into shape's buffer (growing it if needed), queuing the
    // upload into `updates` (merged into beginPass()'s own resourceUpdates
    // parameter by render() - NOT applied via a separate mid-pass
    // cb->resourceUpdate() call, which QRhi hard-forbids once a pass has
    // started: Q_ASSERT(recordingPass == NoPass) in QRhiGles2::
    // resourceUpdate, confirmed against Qt's own qrhigles2.cpp source -
    // this OpenGL backend merely asserts on the misuse today, but
    // Direct3D11/Vulkan, the actual Phase 5 goal, would hard-crash on it
    // since a render pass is a real hardware boundary there). Appends the
    // shape to `drawList` so its actual draw call can be issued later,
    // once inside the pass - deliberately NOT combined into one call the
    // way the OpenGL-era DrawShape was, since the vertex computation this
    // is called from (RenderSpectrum/RenderGrid/RenderTuningLine) must run
    // entirely BEFORE beginPass now, while the draw itself must run AFTER.
    void PrepareShape(DynamicShape& shape, const std::vector<ShapeVertex>& verts,
                       QRhiGraphicsPipeline* pipeline, QRhiResourceUpdateBatch* updates,
                       std::vector<QueuedDraw>& drawList);
    // Issues every queued draw, in the same order PrepareShape queued them
    // (preserves the original alpha-blended paint order) - called once,
    // after beginPass.
    void IssueQueuedDraws(QRhiCommandBuffer* cb, const std::vector<QueuedDraw>& drawList);

    // Ported from OpenGLSpectrumRenderer::RenderBackground, 2026-09-05 -
    // that class had this (added 2026-09-04 for the fresh-install
    // stuck-on-black bug), this Direct3D11-capable class never did - see
    // a project note for the parity gap
    // this closes. Same library-gradient-first-then-builtin-preset read,
    // drawn as one TriangleStrip band per adjacent stop pair via the
    // existing per-vertex-color pipeline - no separate shader needed.
    void RenderBackground(QRhiResourceUpdateBatch* updates, std::vector<QueuedDraw>& drawList);
    // The receiver's own background picture or live video (Settings > Display > Appearance), drawn above the gradient and below the
    // trace like SpectrumWidget::PaintBackground / OpenGLSpectrumRenderer::RenderBackgroundImage. Has its own textured pipeline.
    void RenderBackgroundImage(QRhiResourceUpdateBatch* updates, std::vector<QueuedDraw>& drawList);
    void RenderSpectrum(QRhiResourceUpdateBatch* updates, std::vector<QueuedDraw>& drawList);
    void RenderGrid(QRhiResourceUpdateBatch* updates, std::vector<QueuedDraw>& drawList);
    void RenderTuningLine(QRhiResourceUpdateBatch* updates, std::vector<QueuedDraw>& drawList);
    /// Filter-bar triangle strip split around the frequency readout (see SplitBarAroundReadout).
    [[nodiscard]] std::vector<ShapeVertex> BarStripAroundReadout(double loFraction, double hiFraction, float r, float g, float b, float a, int minTopPx) const;

    [[nodiscard]] std::optional<double> HitTestDxSpot(const QPoint& pos) const;
    // Mirrors SpectrumWidget::GetSpotFont/GetSpotTextColor exactly - see
    // that class's own header remarks (spectrum_widget.hpp) for the full
    // 2026-09-05 history. Falls back to Courier 8pt / cyan (0,220,255),
    // this renderer's own original hardcoded values.
    [[nodiscard]] QFont GetSpotFont() const;
    [[nodiscard]] QColor GetSpotTextColor() const;
    double ChooseNiceTickStepHz(double visibleSpanHz, int targetTickCount);
    // Band-plan colour bar - QRhi twin of SpectrumWidget::PaintBandSegments
    // (spectrum_widget.cpp) / OpenGLSpectrumRenderer::PaintBandSegments -
    // see kBandPlanSegments's own remarks (radio_constants.hpp).
    void PaintBandSegments(QPainter& painter, int barTop, int barHeight);
    // Shared by the DX-spot and digital-spot overlays - see
    // OpenGLSpectrumRenderer::PaintSpotOverlay's own remarks
    // (opengl_spectrum_renderer.hpp), mirrored here.
    void PaintSpotOverlay(const std::vector<SpectrumSpot>& spots, const QColor& color, int widgetHeight);
    // See OpenGLSpectrumRenderer's own identical 2026-09-28 remarks
    // (opengl_spectrum_renderer.hpp) for both of these - QRhi twin.
    static constexpr int kBandSegmentBarHeight = 13;
    [[nodiscard]] int RulerZoneHeightPixels() const;
    /// The height of the trace and everything measured against it: the widget less the frequency ruler below it.
    [[nodiscard]] int TraceAreaHeight() const { return std::max(1, height() - RulerZoneHeightPixels()); }
    /// Just below the lowest DX or decode label showing (SpotsBottomPx); 0 when none.
    [[nodiscard]] int SpotLabelsBottomPx() const;
    void UpdatePeakHold(const std::vector<float>& pixels);
    int NoiseFloorLineYPixels() const;
    void HandlePinchGesture(QPinchGesture* gesture);

    QColor GetTraceColorFromSettings() const;
    QColor GetFillColorFromSettings() const;
    // Mirrors SpectrumWidget::GetRxFilterBarColor/GetTxFilterBarColor
    // exactly - see that class's own header remarks (spectrum_widget.hpp).
    QColor GetRxFilterBarColor() const;
    bool _isRx2 = false;
    QColor GetTxFilterBarColor() const;
    /// RX2 own colour tabs, 2026-09-22 - see SpectrumWidget::Rx2AwareProperty's own remarks (spectrum_widget.hpp),
    /// identical mechanism.
    [[nodiscard]] QVariant Rx2AwareProperty(const char* rx1Key, const char* rx2Key) const {
        QVariant v;
        if (_isRx2) v = qApp->property(rx2Key);
        if (!v.isValid() || (v.typeId() == QMetaType::QString && v.toString().isEmpty())) v = qApp->property(rx1Key);
        return v;
    }

    // GPU resources - all 3 share the same shader pair/vertex layout/SRB,
    // differing only in primitive topology. See this class's own header
    // remarks for why this replaces the OpenGL version's separate
    // _traceProgram/_gridProgram split. A 4th pipeline
    // (QRhiGraphicsPipeline::TriangleFan, for the RX/TX passband quads) was
    // removed in Phase 5 (2026-09-03) - QRhi exposes TriangleFan as a valid
    // Topology enumerator, but Direct3D11 hardware has no native fan
    // primitive; Qt's D3D11 backend hits Q_UNREACHABLE() the moment a
    // pipeline using it is actually drawn (confirmed via a real Debug-build
    // crash, qrhid3d11.cpp's own toD3DTopology()). The RX/TX passband
    // quads' 4 vertices are cheap to reorder into TriangleStrip order
    // instead (BL, BR, TL, TR rather than a fan's BL, BR, TR, TL) - see
    // RenderTuningLine's own remarks - so they now share
    // _pipelineTriangleStrip like the trace fill does, no separate pipeline
    // needed.
    QRhiBuffer* _clipCorrectionBuffer = nullptr; // 1 mat4 UBO, set once in initialize()
    QRhiShaderResourceBindings* _srb = nullptr;
    QRhiGraphicsPipeline* _pipelineTriangleStrip = nullptr; // trace/custom-gradient fill/RX/TX passband quads
    QRhiGraphicsPipeline* _pipelineLines = nullptr;         // grid lines (disjoint segments)
    QRhiGraphicsPipeline* _pipelineLineStrip = nullptr;     // trace/peak-hold/noise-floor/tuning lines

    QRhiBuffer* _imageUniformBuffer = nullptr;   // mat4 clip correction + vec4 (x = opacity)
    QRhiBuffer* _imageVertexBuffer = nullptr;    // 4 x (x, y, u, v)
    QRhiTexture* _imageTexture = nullptr;
    QRhiSampler* _imageSampler = nullptr;
    QRhiShaderResourceBindings* _imageSrb = nullptr;
    QRhiGraphicsPipeline* _imagePipeline = nullptr;
    QString _bgImageLoadedPath;
    QSize _bgImageSize;                          // size of the picture now in _imageTexture; empty = nothing to draw
    std::shared_ptr<VideoBackground> _bgVideo;   // live wallpaper decoder when the chosen file is a video
    QTimer* _bgVideoTimer = nullptr;             // repaints about 30 times a second while a video is shown
    qint64 _bgVideoSequence = -1;

    DynamicShape _bgShape; // full-viewport background gradient strip - see RenderBackground's own remarks
    DynamicShape _fillShape;
    DynamicShape _traceLineShape;
    DynamicShape _peakHoldLineShape;
    DynamicShape _noiseFloorLineShape;
    DynamicShape _gridLinesShape;
    DynamicShape _tuningLineShape;
    DynamicShape _rxPassbandShape;
    DynamicShape _txPassbandShape;

    // Spectrum data
    std::vector<float> _pixels;
    float _minDb = -125.0f;
    float _maxDb = -25.0f;

    // Active Peak Hold state - identical algorithm/state shape to
    // OpenGLSpectrumRenderer's own copy, see that class's own remarks for
    // why this stays a separate copy rather than a shared base.
    bool _peakHoldEnabled = false;
    double _peakHoldHangTimeSeconds = 0.100;
    double _peakHoldDropRateDbPerSec = 6.0;
    std::vector<float> _peakHoldValues;
    std::vector<double> _peakHoldHangRemaining;
    std::chrono::steady_clock::time_point _peakHoldLastUpdate;
    bool _peakHoldTimerValid = false;

    bool _noiseFloorEnabled = false;
    double _noiseFloorDb = -125.0;

    std::vector<SpectrumSpot> _dxSpots;
    std::vector<SpectrumSpot> _digitalSpots;
    SpotFollower _spotFollower;   // where the names are when they follow the signal

    // Ruler/UI state
    double _rulerMinHz = 0.0;
    double _rulerMaxHz = 0.0;
    double _tunedHz = 0.0;
    double _txFilterLowOffsetHz = 0.0;
    double _txFilterHighOffsetHz = 0.0;
    bool _txFilterVisible = false;
    double _rxFilterLowOffsetHz = 0.0;
    double _rxFilterHighOffsetHz = 0.0;
    bool _rxFilterVisible = false;
    double _baseStepHz = 1000.0;

    bool _ultraQuality = true;
    bool _waterfallRulerLabelsEnabled = true;

    // Input handling - identical to OpenGLSpectrumRenderer's own copy.
    static constexpr int kDragThresholdPixels = 3;
    bool _mouseDown = false;
    bool _dragMoved = false;
    bool _scaleDragging = false;   // the press became a drag of the level scale
    QPoint _mouseDownPos;

    static constexpr int kNoiseFloorHitTolerancePixels = 6;
    bool _draggingNoiseFloor = false;
};

} // namespace hl2::gui
