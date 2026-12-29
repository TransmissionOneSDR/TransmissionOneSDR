#pragma once

#include <algorithm>
#include <chrono>
#include <optional>
#include <limits>
#include <vector>
#include <QColor>
#include <QFont>
#include <QOpenGLWidget>
#include <QOpenGLShaderProgram>
#include <QOpenGLBuffer>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLTexture>
#include <QTimer>
#include <memory>

#include "video_background.hpp"

#include <QCoreApplication>
#include <QVariant>
#include <QVector4D>
#include "custom_gradient.hpp"
#include "spectrum_spot.hpp"

class QGestureEvent;
class QPinchGesture;
class QPainter;

namespace hl2::gui {

// OpenGL GPU-accelerated spectrum renderer, 2026-08-15 (user: Phase 2
// enhancement for RTX 3060 + 2K/4K). Replaces QPainter-based rendering with
// OpenGL compute shaders for:
// - Real-time dB→color mapping on GPU
// - 16-bit float precision throughout
// - Adaptive antialiasing at native device resolution
//
// Shader pipeline:
// 1. Compute shader: pixel-wise dB value → RGBA color (16-bit float)
// 2. The trace, fill and grid are drawn as vertex geometry (the waterfall is a separate widget)
class OpenGLSpectrumRenderer : public QOpenGLWidget, public SpotSource {
    Q_OBJECT

public:
    explicit OpenGLSpectrumRenderer(QWidget* parent = nullptr);
    ~OpenGLSpectrumRenderer();

    // Set new spectrum pixel data (dB values from WDSP analyzer).
    void SetPixels(const std::vector<float>& pixels);

    // A new waterfall row has arrived: repaints (the waterfall itself is a separate widget).
    void PushRow(const std::vector<float>& row);

    // Frequency ruler + tuning line, same interface as SpectrumWidget.
    void SetFrequencyRange(double minHz, double maxHz, double tunedHz);
    void SetTxFilterEdges(double lowOffsetHz, double highOffsetHz, bool visible);
    // RX passband shading, 2026-08-16 - GPU-renderer twin of
    // SpectrumWidget::SetRxFilterEdges (see its own remarks); same
    // low/high-offset-from-tuned-frequency convention.
    void SetRxFilterEdges(double lowOffsetHz, double highOffsetHz, bool visible);
    void SetBaseStepHz(double hz) { _baseStepHz = hz; }

    // Toggle ultra-quality rendering (already on for Phase 2).
    void SetUltraQuality(bool enabled) { _ultraQuality = enabled; }

    // Phase 3f: Waterfall AGC (auto-leveling), 2026-08-15 (user: enhance
    // waterfall visibility with brightness/contrast adjustment).
    void SetWaterfallAgcEnabled(bool enabled) { _waterfallAgcEnabled = enabled; }
    void SetWaterfallAgcLevel(int level) { _waterfallAgcLevel = level; } // 0-100 scale

    // Phase 3g: Waterfall color gradient presets, 2026-08-15 (user: match
    // spectrum gradient settings for visual cohesion). Same presets as
    // spectrum: Classic Green, Blue, Fire, Purple.
    // Custom (user-edited library) waterfall gradient, 2026-09-20 (user: waterfall gradient should have a colour
    // picker like the other gradient boxes). Stops use CustomGradient's convention: offset 0.0 = peak/loudest,
    // 1.0 = floor. Up to 16 stops reach the shader; an empty list (or < 2 stops) falls back to the named preset.
    void SetWaterfallCustomStops(std::vector<GradientStop> stops) {
        std::sort(stops.begin(), stops.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
        if (stops.size() > 16) stops.resize(16);
        _waterfallCustomStops = std::move(stops);
        ++_customStopsVersion;
        update();
    }

    void SetWaterfallGradientPreset(const QString& preset) {
        _waterfallGradientPreset = preset;
        // Phase 3k: Map preset name to shader gradient index
        if (preset == "Blue") _shaderGradientPreset = 1;
        else if (preset == "Fire") _shaderGradientPreset = 2;
        else if (preset == "Purple") _shaderGradientPreset = 3;
        else _shaderGradientPreset = 0; // Classic Green
        update();
    }

    // Phase 3h: Enable/disable waterfall frequency ruler labels
    void SetIsRx2(bool rx2) { _isRx2 = rx2; update(); } // RX2 reads its own bandwidth-bar color/opacity settings
    void SetWaterfallRulerLabelsEnabled(bool enabled) { _waterfallRulerLabelsEnabled = enabled; update(); }

    QSize sizeHint() const override { return QSize(800, 300); }

    // dB display range - see SpectrumWidget::SetDbRange's own remarks
    // (spectrum_widget.hpp) for the full real-per-surface-value story;
    // this is the GPU renderer's own twin, same reasoning. This controls
    // the SPECTRUM TRACE's own dB->color/height mapping.
    [[nodiscard]] float MinDb() const { return _minDb; }
    [[nodiscard]] float MaxDb() const { return _maxDb; }
    void SetDbRange(float minDb, float maxDb) {
        _minDb = minDb;
        _maxDb = maxDb;
        update();
    }

    void SetWaterfallDbRange(float minDb, float maxDb) {
        _waterfallMinDb = minDb;
        _waterfallMaxDb = maxDb;
    }

    // Active Peak Hold - GPU renderer's own twin of SpectrumWidget's
    // identical feature (spectrum_widget.hpp's own remarks have the full
    // real reference-field/algorithm-provenance story). Same CPU-side
    // hold/hang/decay tracking, drawn as a second line-strip reusing this
    // class's own existing trace shader/VAO machinery.
    void SetPeakHoldEnabled(bool enabled);
    void SetPeakHoldParams(double hangTimeSeconds, double dropRateDbPerSec) {
        _peakHoldHangTimeSeconds = hangTimeSeconds;
        _peakHoldDropRateDbPerSec = dropRateDbPerSec;
    }

    // Show Noise Floor - GPU renderer's own twin of SpectrumWidget's
    // identical feature (spectrum_widget.hpp's own remarks have the full
    // story). A flat reference line (just 2 vertices, unlike Peak Hold's
    // per-pixel line-strip), drawn via the same trace shader/buffer
    // pattern with its own dedicated buffer/VAO.
    void SetNoiseFloorEnabled(bool enabled) {
        _noiseFloorEnabled = enabled;
        update();
    }
    void SetNoiseFloorLevel(double dbValue) {
        _noiseFloorDb = dbValue;
        if (_noiseFloorEnabled) update();
    }

    /// DX Cluster spot overlay - GPU renderer's own twin of
    /// SpectrumWidget::SetDxSpots (see its own remarks, spectrum_widget.hpp).
    /// Drawn via the SAME QPainter-on-QOpenGLWidget overlay pass this
    /// class already uses for its frequency-ruler labels (paintGL's own
    /// remarks) - not a new GL shader/VAO, since it's plain text.
    void SetDxSpots(const std::vector<SpectrumSpot>& spots) {
        _dxSpots = spots;
        update();
    }

    /// Digital-mode (FT8/FT4/WSPR) decode markers - GPU renderer's own
    /// twin of SpectrumWidget::SetDigitalSpots (see its own remarks).
    void SetDigitalSpots(const std::vector<SpectrumSpot>& spots) {
        _digitalSpots = spots;
        update();
    }

signals:
    void TuneRequested(double fractionX);
    /// DX spot click-to-tune - GPU renderer's own twin of
    /// SpectrumWidget::SpotTuneRequested (see its own remarks,
    /// spectrum_widget.hpp) - identical contract.
    void SpotTuneRequested(double freqHz);
    /// The left button is being dragged up or down: slide the level scale. `dyPixels` is measured from the press (down is positive); `begin` marks the first call of a drag.
    void ScaleDragged(int dyPixels, bool begin);
    void FrequencyStepRequested(int numSteps, double stepHz);
    void PinchZoomPanRequested(double zoomDelta, double panDeltaFraction);
    // Show Noise Floor manual drag - GPU renderer's own twin of
    // SpectrumWidget::NoiseFloorDragged, identical contract.
    void NoiseFloorDragged(double dbValue);

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    bool event(QEvent* event) override;

private:
    void CompileShaders();
    void SetupBuffers();
    void UpdateSpectrumTexture() { UpdateSpectrumTexture(_minDb, _maxDb); }
    void UpdateSpectrumTexture(float minDb, float maxDb);
    // Spectrum background gradient, 2026-09-04 - GPU renderer's own twin
    // of SpectrumWidget::PaintBackground (see its own remarks). This
    // renderer previously had NO background gradient support at all -
    // just a fixed glClearColor(0,0,0,1) set once in initializeGL - so
    // every SpectrumBgGradientSelectedId/SpectrumBgPresetName change was
    // silently a no-op for any user on GPU rendering (user: "the
    // background gradients are not working on the fresh install", then
    // "it is stuck on black again" after the fresh-install default itself
    // was fixed - the real bug was this, not the default). Drawn as a
    // single full-viewport GL_TRIANGLE_STRIP (left/right vertex pair per
    // gradient stop, reusing _traceProgram's own position+per-vertex-color
    // layout) right after glClear, so the trace fill's own translucent
    // alpha blends over it exactly like the CPU widget's paintEvent order.
    void RenderBackground();
    void RenderSpectrum();
    void RenderGrid();
    void RenderTuningLine();
    void HandlePinchGesture(QPinchGesture* gesture);
    // DX spot click-to-tune hit-test - GPU renderer's own twin of
    // SpectrumWidget::HitTestDxSpot (see its own remarks) - same formula
    // paintGL's own DX-spot overlay pass uses, just in this class's own
    // Qt-pixel-space (yPixel = height()*(1-frac)) convention.
    [[nodiscard]] std::optional<double> HitTestDxSpot(const QPoint& pos) const;
    // Mirrors SpectrumWidget::GetSpotFont/GetSpotTextColor exactly - see
    // that class's own header remarks (spectrum_widget.hpp) for the full
    // 2026-09-05 history. Falls back to Courier 8pt / cyan (0,220,255),
    // this renderer's own original hardcoded values.
    [[nodiscard]] QFont GetSpotFont() const;
    [[nodiscard]] QColor GetSpotTextColor() const;
    double ChooseNiceTickStepHz(double visibleSpanHz, int targetTickCount);
    // Band-plan colour bar - GPU-renderer twin of SpectrumWidget::
    // PaintBandSegments (spectrum_widget.cpp), see kBandPlanSegments's own
    // remarks (radio_constants.hpp). `barTop`/`barHeight` are this
    // renderer's own ruler-label QPainter overlay's coordinates (see the
    // paintGL call site), not a reserved widget strip like the CPU
    // widget's kRulerHeight - this renderer has no such strip, its ruler
    // sits directly on top of the live trace.
    void PaintBandSegments(QPainter& painter, int barTop, int barHeight);
    // Shared by the DX-spot and digital-spot overlays, 2026-10-02 - see
    // SpectrumWidget::PaintSpotOverlay's own remarks (spectrum_widget.hpp),
    // this is that same extraction mirrored for this renderer's own
    // QPainter-on-QOpenGLWidget overlay pass.
    void PaintSpotOverlay(const std::vector<SpectrumSpot>& spots, const QColor& color, int widgetHeight);
    // Promoted from a local constexpr inside the ruler-paint block,
    // 2026-09-28 (user: "the spots text displayed in the spectrum window
    // needs adjusted so as the spot labels dont land in the band data
    // plan and frequency ruler") - RulerZoneHeightPixels below needs the
    // same value the ruler block itself uses, so it has to be reachable
    // from both places rather than a copy local to just one of them.
    static constexpr int kBandSegmentBarHeight = 13;
    // How tall the reserved ruler+band-plan-bar zone at the top of this
    // widget currently is (0 if the ruler labels are off, or no ruler
    // range is active) - the real root cause of DX spot labels landing on
    // top of the ruler/band bar: this renderer draws its ruler and its DX
    // spot labels as two INDEPENDENT QPainter overlays directly on the
    // trace (unlike SpectrumWidget's own reserved-strip-plus-translate
    // approach), so the spot-label block needs to know this renderer's
    // own current ruler height explicitly rather than inheriting it "for
    // free" the way SpectrumWidget's translated coordinate space does.
    [[nodiscard]] int RulerZoneHeightPixels() const;
    /// The height of the trace and everything measured against it: the widget less the frequency ruler below it.
    [[nodiscard]] int TraceAreaHeight() const { return std::max(1, height() - RulerZoneHeightPixels()); }
    /// Just below the lowest DX or decode label showing (SpotsBottomPx); 0 when none.
    [[nodiscard]] int SpotLabelsBottomPx() const;
    void UpdatePeakHold(const std::vector<float>& pixels);
    int NoiseFloorLineYPixels() const; // widget pixel-space y (Qt convention, top=0) of the current noise-floor line - see NoiseFloorDragged's own remarks

    // BUGFIX (08-15): RenderSpectrum previously just painted the whole
    // viewport as one flat dB->color rectangle (the compute shader's own
    // per-column color, stretched to fill every row) - it never varied
    // height with signal level, so it looked frozen/static next to the
    // waterfall genuinely scrolling below it. These two helpers read the
    // SAME qApp trace/fill properties SpectrumWidget::GetTraceColor/
    // GetSpectrumFillColor already read (SpectrumTracePreset/
    // SpectrumTraceOpacity/SpectrumGradientPreset), so a real trace LINE
    // (see RenderSpectrum's own remarks) matches the CPU renderer's
    // look and stays live-consistent with the same GUI Settings controls.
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

    // GPU resources
    QOpenGLShaderProgram* _computeProgram = nullptr;
    QOpenGLShaderProgram* _gridProgram = nullptr;
    // Trace-line shader (position + per-vertex color), 2026-08-15 - draws the
    // real spectrum trace (RenderSpectrum) as vertex geometry instead of a
    // flat color-mapped rectangle. See RenderSpectrum's own remarks.
    QOpenGLShaderProgram* _traceProgram = nullptr;
    QOpenGLBuffer _spectrumBuffer;
    QOpenGLBuffer _waterfallBuffer;
    QOpenGLBuffer _bgBuffer; // Full-viewport background gradient strip - see RenderBackground's own remarks
    QOpenGLBuffer _traceLineBuffer; // Line-strip: one (pos,color) vertex per pixel column
    QOpenGLBuffer _traceFillBuffer; // Triangle-strip: trace point + floor point per column
    QOpenGLBuffer _peakHoldLineBuffer; // Line-strip: Active Peak Hold overlay, same layout as _traceLineBuffer
    QOpenGLBuffer _noiseFloorLineBuffer; // 2-vertex flat line: Show Noise Floor overlay, same layout as _traceLineBuffer
    // Grid/tuning-line overlay buffers, 2026-09-13 perf fix - these 4 used
    // to be local QOpenGLBuffer/QOpenGLVertexArrayObject stack objects in
    // RenderGrid/RenderTuningLine, so every single frame paid a real
    // glGenBuffers/glGenVertexArrays + glDeleteBuffers/glDeleteVertexArrays
    // round trip (driver-side object churn) on top of the actual vertex
    // upload, unlike every other buffer in this class which is a
    // create-once-reuse member like _noiseFloorLineBuffer above. Same
    // create-once-reuse pattern now; vertex data is still re-uploaded every
    // frame since the geometry (grid line count/position, passband edges,
    // tune position) can genuinely change frame to frame - only the GL
    // object lifetime churn was ever wasteful.
    QOpenGLBuffer _gridLineBuffer;
    QOpenGLVertexArrayObject _gridLineVAO;
    QOpenGLBuffer _rxPassbandBuffer;
    QOpenGLVertexArrayObject _rxPassbandVAO;
    QOpenGLBuffer _tuneLineBuffer;
    QOpenGLVertexArrayObject _tuneLineVAO;
    QOpenGLBuffer _txPassbandBuffer;
    QOpenGLVertexArrayObject _txPassbandVAO;
    QOpenGLVertexArrayObject _vao;
    QOpenGLVertexArrayObject _bgVAO;
    // Spectrum background picture (see spectrum_bg_image.hpp): a textured quad drawn after the gradient and before the trace.
    QOpenGLShaderProgram* _imageProgram = nullptr;
    QOpenGLTexture* _bgImageTexture = nullptr;
    QString _bgImageLoadedPath;
    QString _bgSettingPath;        // the path _bgSettingIsVideo was worked out for
    bool _bgSettingIsVideo = false;
    QSize _bgImageSize;
    std::shared_ptr<VideoBackground> _bgVideo;   // live wallpaper decoder when the chosen file is a video
    QTimer* _bgVideoTimer = nullptr;             // repaints about 30 times a second while a video is shown, so it plays even when no radio data arrives
    qint64 _bgVideoSequence = -1;
    QOpenGLBuffer _imageBuffer;
    QOpenGLVertexArrayObject _imageVAO;
    void RenderBackgroundImage();
    QOpenGLVertexArrayObject _traceLineVAO;
    QOpenGLVertexArrayObject _traceFillVAO;
    QOpenGLVertexArrayObject _peakHoldLineVAO;
    QOpenGLVertexArrayObject _noiseFloorLineVAO;
    QOpenGLTexture* _spectrumTexture = nullptr; // 16-bit float RGBA
    QOpenGLTexture* _gradientLUT = nullptr; // Color gradient lookup table

    // Spectrum data
    std::vector<float> _pixels;
    // See SetDbRange's own remarks - this default is RX1's own real live
    // value, only matters for an instance nobody calls SetDbRange on.
    float _minDb = -125.0f;
    float _maxDb = -25.0f;
    // See SetWaterfallDbRange's own remarks - default is RX1's own real
    // live waterfall value, distinct from _minDb/_maxDb's own grid default.
    float _waterfallMinDb = -140.0f;
    float _waterfallMaxDb = -80.0f;

    // UpdateSpectrumTexture skip-cache, 2026-09-13 perf fix - real found
    // issue: paintGL calls UpdateSpectrumTexture() every single frame,
    // including for update() calls triggered by setters that never touch
    // anything the compute shader actually reads (filter-edge markers,
    // peak-hold toggle, noise-floor line/level, DX spot overlay, mouse-
    // drag) - each one a full SSBO re-upload + compute dispatch +
    // memory barrier for byte-for-byte identical output. Tracked here
    // instead of scattered per-setter dirty flags, so this can't miss a
    // setter that changes one of these inputs by a different path (e.g. a
    // future one, or the qApp-property-based traceOpacity, which isn't
    // owned by any setter of this class at all). NaN/-1 sentinels
    // guarantee the very first call always runs for real.
    bool _pixelsChangedSinceUpload = true;
    float _lastSpectrumUpdateMinDb = std::numeric_limits<float>::quiet_NaN();
    float _lastSpectrumUpdateMaxDb = std::numeric_limits<float>::quiet_NaN();
    int _lastSpectrumUpdateOpacity = -1;
    int _lastSpectrumUpdateGradientPreset = -1;

    // Active Peak Hold state - see SetPeakHoldEnabled's own remarks.
    // Identical algorithm/state shape to SpectrumWidget's own (CPU
    // renderer) - kept as two independent copies rather than shared code
    // since the two renderer classes don't otherwise share an
    // implementation base, matching this codebase's own established
    // "duplicate rather than force a shared abstraction across these two
    // genuinely different rendering backends" precedent.
    bool _peakHoldEnabled = false;
    double _peakHoldHangTimeSeconds = 0.100;
    double _peakHoldDropRateDbPerSec = 6.0;
    std::vector<float> _peakHoldValues;
    std::vector<double> _peakHoldHangRemaining;
    std::chrono::steady_clock::time_point _peakHoldLastUpdate;
    bool _peakHoldTimerValid = false;

    // Show Noise Floor state - see SetNoiseFloorEnabled's own remarks.
    bool _noiseFloorEnabled = false;
    double _noiseFloorDb = -125.0;

    // DX Cluster spot overlay - see SetDxSpots's own remarks.
    std::vector<SpectrumSpot> _dxSpots;
    // Digital-mode decode markers - see SetDigitalSpots's own remarks.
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

    // Rendering options
    bool _ultraQuality = true;
    int _waterfallScrollOffset = 0; // GPU-side waterfall scroll position

    // Phase 3f: Waterfall AGC (auto-leveling) state
    bool _waterfallAgcEnabled = true; // Default enabled for optimal visibility
    int _waterfallAgcLevel = 50;      // 0-100 scale (50 = moderate leveling)

    // Phase 3l: AGC refinement - histogram-based auto-leveling (infrastructure ready)
    double _measuredWaterfallBrightness = 0.5; // 0-1 scale (cached measurement)
    bool _autoAgcEnabled = false;               // Future: enable histogram-based auto-tuning

    // Phase 3g: Waterfall gradient preset (Classic Green, Blue, Fire, Purple)
    QString _waterfallGradientPreset = "Classic Green"; // Default matches spectrum

    // Phase 3k: Shader-side gradient baking (0=Green, 1=Blue, 2=Fire, 3=Purple)
    int _shaderGradientPreset = 0;

    // Custom waterfall gradient stops (empty = use _shaderGradientPreset) and a version that invalidates the
    // compute-shader skip cache when they change.
    std::vector<GradientStop> _waterfallCustomStops;
    int _customStopsVersion = 0;
    int _lastSpectrumUpdateStopsVersion = -1;

    // Phase 3h: Waterfall frequency ruler labels (render frequency text at ticks)
    bool _waterfallRulerLabelsEnabled = true;

    // Phase 3i: Performance metrics (detailed frame time breakdown)
    struct FrameMetrics {
        double computeShaderMs = 0.0;
        double spectrumRenderMs = 0.0;
        double gridRenderMs = 0.0;
        double tuningLineMs = 0.0;
        double waterfallRenderMs = 0.0;
        double totalMs = 0.0;
        double fps = 0.0;
    };
    FrameMetrics _frameMetrics;
    FrameMetrics _avgFrameMetrics; // Moving average

    // Input handling
    static constexpr int kDragThresholdPixels = 3;
    bool _mouseDown = false;
    bool _dragMoved = false;
    bool _scaleDragging = false;   // the press became a drag of the level scale
    QPoint _mouseDownPos;

    // Show Noise Floor drag state - see NoiseFloorDragged's own remarks.
    static constexpr int kNoiseFloorHitTolerancePixels = 6;
    bool _draggingNoiseFloor = false;
};

} // namespace hl2::gui
