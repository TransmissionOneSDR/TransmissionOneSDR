#include "opengl_spectrum_renderer.hpp"
#include "scale_drag.hpp"
#include "spectrum_bg_image.hpp"
#include "video_background.hpp"
#include "spectrum_grid_style.hpp"
#include "gradient_utils.hpp"
#include "custom_gradient.hpp"
#include "radio_constants.hpp"

#include <QApplication>
#include <QMouseEvent>
#include <QGestureEvent>
#include <QPinchGesture>
#include <QSettings>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLExtraFunctions>
#include <QDateTime>
#include <QPainter>
#include <QFont>
#include <QFontMetrics>
#include <cmath>
#include <algorithm>
#include <vector>

namespace hl2::gui {

OpenGLSpectrumRenderer::OpenGLSpectrumRenderer(QWidget* parent)
    : QOpenGLWidget(parent), SpotSource(static_cast<const QWidget*>(this)) {
    setAttribute(Qt::WA_OpaquePaintEvent);   // it draws every pixel, so the panels behind need not be repainted on each frame
    setMinimumHeight(60);
    grabGesture(Qt::PinchGesture);
    qDebug() << "OpenGL Spectrum Renderer created (Phase 2 - GPU accelerated, HiDPI ready)";
}

OpenGLSpectrumRenderer::~OpenGLSpectrumRenderer() {
    // Safety: makeCurrent() can fail if widget was never shown
    try {
        makeCurrent();
    } catch (...) {
        qWarning() << "OpenGL context cleanup failed (widget may never have been initialized)";
        return;
    }

    delete _computeProgram;
    delete _traceProgram;
    delete _imageProgram;
    delete _bgImageTexture;
    delete _gridProgram;
    delete _spectrumTexture;
    delete _gradientLUT;

    try {
        doneCurrent();
    } catch (...) {
        qWarning() << "Failed to release OpenGL context";
    }
}

void OpenGLSpectrumRenderer::initializeGL() {
    makeCurrent();

    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();
    qDebug() << "Initializing OpenGL Spectrum Renderer";
    qDebug() << "Vendor:" << (const char*)f->glGetString(GL_VENDOR);
    qDebug() << "Renderer:" << (const char*)f->glGetString(GL_RENDERER);
    qDebug() << "Version:" << (const char*)f->glGetString(GL_VERSION);

    f->glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    f->glEnable(GL_BLEND);
    f->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    CompileShaders();
    SetupBuffers();

    // Create 16-bit float texture for spectrum
    _spectrumTexture = new QOpenGLTexture(QOpenGLTexture::Target2D);
    _spectrumTexture->setSize(1024, 1);
    _spectrumTexture->setFormat(QOpenGLTexture::RGBA16F);
    _spectrumTexture->allocateStorage();
    _spectrumTexture->setMinificationFilter(QOpenGLTexture::Linear);
    _spectrumTexture->setMagnificationFilter(QOpenGLTexture::Linear);

    // Phase 2d: Gradient LUT texture for smooth color interpolation
    // 256-entry 1D texture: [0, 1] normalized → RGBA16F spectrum colors
    _gradientLUT = new QOpenGLTexture(QOpenGLTexture::Target1D);
    _gradientLUT->setSize(256);
    _gradientLUT->setFormat(QOpenGLTexture::RGBA16F);
    _gradientLUT->allocateStorage();

    // Build smooth gradient: green → amber → red
    std::vector<uint16_t> gradientData(256 * 4);
    for (int i = 0; i < 256; ++i) {
        float normalized = i / 255.0f;
        uint16_t r, g, b;

        if (normalized < 0.55f) {
            // Green region (0.0-0.55)
            float t = normalized / 0.55f;
            r = static_cast<uint16_t>(60 * 257 * (1.0f - t * 0.7f));
            g = static_cast<uint16_t>(220 * 257);
            b = static_cast<uint16_t>(60 * 257);
        } else if (normalized < 0.78f) {
            // Amber transition (0.55-0.78)
            float t = (normalized - 0.55f) / 0.23f;
            r = static_cast<uint16_t>((60 + 164 * t) * 257);
            g = static_cast<uint16_t>(220 * 257 * (1.0f - t * 0.4f));
            b = static_cast<uint16_t>((60 - 12 * t) * 257);
        } else {
            // Red region (0.78-1.0)
            float t = (normalized - 0.78f) / 0.22f;
            r = static_cast<uint16_t>((224 - 7 * t) * 257);
            g = static_cast<uint16_t>((132 - 53 * t) * 257);
            b = static_cast<uint16_t>((48 + 15 * t) * 257);
        }

        gradientData[i * 4 + 0] = r;
        gradientData[i * 4 + 1] = g;
        gradientData[i * 4 + 2] = b;
        gradientData[i * 4 + 3] = 0xFFFF; // Opaque
    }

    _gradientLUT->setData(QOpenGLTexture::RGBA, QOpenGLTexture::Float16, gradientData.data());
    _gradientLUT->setMinificationFilter(QOpenGLTexture::Linear);
    _gradientLUT->setMagnificationFilter(QOpenGLTexture::Linear);

    // BUGFIX (08-15): No doneCurrent() here - Qt calls initializeGL() with the
    // context already current and keeps using it immediately afterward for its
    // own internal framebuffer setup. This was likely the actual FIRST crash
    // trigger: initializeGL() runs exactly once, the very first time the
    // widget is shown - releasing the context here was the earliest point in
    // the whole file where the same context-lifecycle bug (see
    // UpdateSpectrumTexture's own remarks) could fire. The makeCurrent() at
    // the top of this function is harmless/redundant (Qt guarantees it's
    // already current) and is left in place per Qt's own documented defensive
    // convention for initializeGL - only the matching doneCurrent() is wrong.
}

void OpenGLSpectrumRenderer::CompileShaders() {
    // Phase 2b: Compute shader for GPU-side dB→RGBA16F color mapping
    // Runs in parallel on RTX 3060's 3584 CUDA cores (massive speedup vs CPU)
    const char* computeShaderSrc = R"(
#version 430 core

layout(std430, binding = 0) readonly buffer SpectrumData {
    float dbValues[];
};

layout(rgba16f, binding = 0) uniform writeonly image1D spectrumImage;

uniform float minDb;
uniform float maxDb;
uniform float traceOpacity;
uniform int spectrumLength;
uniform int gradientPreset;  // Phase 3k: 0=Green, 1=Blue, 2=Fire, 3=Purple
uniform int customStopCount;   // >= 2: use customStops instead of the preset
uniform vec4 customStops[16];  // rgb 0-1, offset (0 = peak/loudest .. 1 = floor)

// Spectrum fill colors - Phase 3k: Shader-side gradient baking
vec4 GetSpectrumColor(float normalized) {
    float alpha = traceOpacity / 100.0;

    if (customStopCount >= 2) {
        float f = 1.0 - normalized; // stop offset 0 = loudest
        vec3 c = customStops[customStopCount - 1].rgb;
        if (f <= customStops[0].a) {
            c = customStops[0].rgb;
        } else {
            for (int i = 0; i < customStopCount - 1; i++) {
                float a = customStops[i].a;
                float b = customStops[i + 1].a;
                if (f >= a && f <= b) {
                    float t = b > a ? (f - a) / (b - a) : 0.0;
                    c = mix(customStops[i].rgb, customStops[i + 1].rgb, t);
                    break;
                }
            }
        }
        return vec4(c, alpha);
    }

    if (gradientPreset == 1) {
        // Blue gradient
        if (normalized < 0.5) {
            return vec4(0.2, 0.4, 0.8, alpha);
        } else if (normalized < 0.75) {
            return vec4(0.0, 0.7, 1.0, alpha);
        } else {
            return vec4(1.0, 0.7, 0.0, alpha);
        }
    } else if (gradientPreset == 2) {
        // Fire gradient (red→orange→yellow)
        if (normalized < 0.33) {
            return vec4(0.5, 0.0, 0.0, alpha);
        } else if (normalized < 0.67) {
            return vec4(1.0, 0.5, 0.0, alpha);
        } else {
            return vec4(1.0, 1.0, 0.0, alpha);
        }
    } else if (gradientPreset == 3) {
        // Purple gradient
        if (normalized < 0.5) {
            return vec4(0.3, 0.0, 0.5, alpha);
        } else if (normalized < 0.75) {
            return vec4(0.6, 0.2, 0.8, alpha);
        } else {
            return vec4(1.0, 0.5, 1.0, alpha);
        }
    } else {
        // Classic Green gradient (default)
        if (normalized < 0.55) {
            return vec4(0.235, 0.804, 0.490, alpha);
        } else if (normalized < 0.78) {
            return vec4(0.878, 0.627, 0.188, alpha);
        } else {
            return vec4(0.851, 0.310, 0.247, alpha);
        }
    }
}

layout(local_size_x = 256) in;
void main() {
    uint idx = gl_GlobalInvocationID.x;
    if (idx >= spectrumLength) return;

    float db = dbValues[idx];

    // Normalize dB value to [0, 1] range
    float normalized = clamp((db - minDb) / (maxDb - minDb), 0.0, 1.0);

    // Get spectrum color and apply to texture (16-bit float precision)
    vec4 color = GetSpectrumColor(normalized);
    imageStore(spectrumImage, int(idx), color);
}
)";

    // Compile compute shader (Phase 2b: dB→color on GPU)
    _computeProgram = new QOpenGLShaderProgram(this);
    if (!_computeProgram->addShaderFromSourceCode(QOpenGLShader::Compute, computeShaderSrc)) {
        qWarning() << "Compute shader compilation failed:" << _computeProgram->log();
    }
    if (!_computeProgram->link()) {
        qWarning() << "Compute program link failed:" << _computeProgram->log();
    }

    // Trace-line shader, 2026-08-15 - position + per-vertex color, used by
    // RenderSpectrum to draw a real dB-height trace line + gradient-fade
    // fill (see RenderSpectrum's own remarks for why the old flat-rectangle
    // approach looked frozen).
    const char* traceVertexSrc = R"(
#version 330 core
layout(location = 0) in vec2 position;
layout(location = 1) in vec4 color;
out vec4 vColor;

void main() {
    gl_Position = vec4(position, 0.0, 1.0);
    vColor = color;
}
)";

    // Dithering (2026-11-03): see shaders/spectrum_shape.frag - the same noise, so a gentle background gradient shows no flat stripes.
    const char* traceFragmentSrc = R"(
#version 330 core
in vec4 vColor;
out vec4 FragColor;

float ditherNoise(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

float ditherTriangle(vec2 p) {
    return ditherNoise(p) + ditherNoise(p + vec2(37.0, 91.0)) - 1.0;   // -1 to +1 level, so the bands go completely
}

void main() {
    float n = ditherTriangle(floor(gl_FragCoord.xy));
    // A colour that is exactly a level (a flat stretch) gets no noise, so a flat black stays black; every other value gets the full dither.
    vec3 v = vColor.rgb * 255.0;
    vec3 isFlat = vec3(1.0) - step(vec3(0.002), abs(v - floor(v + 0.5)));
    FragColor = vec4((v + n * (vec3(1.0) - isFlat)) / 255.0, vColor.a);
}
)";

    _traceProgram = new QOpenGLShaderProgram(this);
    _traceProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, traceVertexSrc);
    _traceProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, traceFragmentSrc);
    if (!_traceProgram->link()) {
        qWarning() << "Trace program link failed:" << _traceProgram->log();
    }
}

void OpenGLSpectrumRenderer::SetupBuffers() {
    _vao.create();
    _spectrumBuffer.create();

}

void OpenGLSpectrumRenderer::SetPixels(const std::vector<float>& pixels) {
    if (_peakHoldEnabled) UpdatePeakHold(pixels);
    _pixels = pixels;
    _pixelsChangedSinceUpload = true;
    update();
}

void OpenGLSpectrumRenderer::SetPeakHoldEnabled(bool enabled) {
    _peakHoldEnabled = enabled;
    if (!enabled) {
        _peakHoldValues.clear();
        _peakHoldHangRemaining.clear();
        _peakHoldTimerValid = false;
    }
    update();
}

void OpenGLSpectrumRenderer::UpdatePeakHold(const std::vector<float>& pixels) {
    // Identical algorithm to SpectrumWidget::UpdatePeakHold - see that
    // method's own remarks for the full reasoning.
    auto now = std::chrono::steady_clock::now();
    if (_peakHoldValues.size() != pixels.size()) {
        _peakHoldValues.assign(pixels.begin(), pixels.end());
        _peakHoldHangRemaining.assign(pixels.size(), _peakHoldHangTimeSeconds);
        _peakHoldLastUpdate = now;
        _peakHoldTimerValid = true;
        return;
    }
    double dt = _peakHoldTimerValid ? std::chrono::duration<double>(now - _peakHoldLastUpdate).count() : 0.0;
    _peakHoldLastUpdate = now;
    _peakHoldTimerValid = true;
    for (size_t i = 0; i < pixels.size(); i++) {
        if (pixels[i] >= _peakHoldValues[i]) {
            _peakHoldValues[i] = pixels[i];
            _peakHoldHangRemaining[i] = _peakHoldHangTimeSeconds;
        } else if (_peakHoldHangRemaining[i] > 0.0) {
            _peakHoldHangRemaining[i] -= dt;
        } else {
            _peakHoldValues[i] -= static_cast<float>(_peakHoldDropRateDbPerSec * dt);
            if (_peakHoldValues[i] < pixels[i]) _peakHoldValues[i] = pixels[i];
        }
    }
}

void OpenGLSpectrumRenderer::SetFrequencyRange(double minHz, double maxHz, double tunedHz) {
    _rulerMinHz = minHz;
    _rulerMaxHz = maxHz;
    _tunedHz = tunedHz;
    update();
}

void OpenGLSpectrumRenderer::SetTxFilterEdges(double lowOffsetHz, double highOffsetHz, bool visible) {
    _txFilterLowOffsetHz = lowOffsetHz;
    _txFilterHighOffsetHz = highOffsetHz;
    _txFilterVisible = visible;
    update();
}

void OpenGLSpectrumRenderer::SetRxFilterEdges(double lowOffsetHz, double highOffsetHz, bool visible) {
    _rxFilterLowOffsetHz = lowOffsetHz;
    _rxFilterHighOffsetHz = highOffsetHz;
    _rxFilterVisible = visible;
    update();
}

void OpenGLSpectrumRenderer::PushRow(const std::vector<float>&) {
    // The waterfall is a widget of its own (see paintGL's remarks): a new row only needs a repaint here.
    update();
}

void OpenGLSpectrumRenderer::UpdateSpectrumTexture(float minDb, float maxDb) {
    // Phase 2b: GPU-side dB→color mapping via compute shader
    // Dispatches compute shader to map dB values → RGBA16F colors in parallel
    //
    // BUGFIX (08-15): This must NOT call makeCurrent()/doneCurrent(). The
    // caller already guarantees the context is current: paintGL() is invoked by
    // Qt with the context already bound (and Qt's own post-paint compositing
    // code in Qt6Gui.dll expects it to STAY current until paintGL returns). The previous doneCurrent() here released the
    // context out from under the caller mid-paint - paintGL's subsequent
    // RenderSpectrum/RenderGrid calls ran with no current
    // context, and Qt's post-paintGL compositing then crashed in Qt6Gui.dll
    // (access violation, always the same fault offset - a real logic bug, not
    // a driver/hardware issue). This is what made the GPU toggle crash 100% of
    // the time on first real paint.
    if (_pixels.empty() || !_computeProgram || !_spectrumTexture) return;

    // Skip cache, 2026-09-13 perf fix - see _pixelsChangedSinceUpload's own
    // header remarks. traceOpacity is read here (not cached from a setter)
    // since qApp's own property isn't owned by any setter of this class.
    int opacity = qApp->property("SpectrumTraceOpacity").toInt();
    if (opacity <= 0) opacity = 100;
    bool unchanged = !_pixelsChangedSinceUpload && minDb == _lastSpectrumUpdateMinDb &&
                      maxDb == _lastSpectrumUpdateMaxDb && opacity == _lastSpectrumUpdateOpacity &&
                      _shaderGradientPreset == _lastSpectrumUpdateGradientPreset &&
                      _customStopsVersion == _lastSpectrumUpdateStopsVersion;
    if (unchanged) return;

    QOpenGLExtraFunctions* f = QOpenGLContext::currentContext()->extraFunctions();

    // Update spectrum data buffer
    if (!_spectrumBuffer.isCreated()) {
        _spectrumBuffer.create();
    }
    _spectrumBuffer.bind();
    _spectrumBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    _spectrumBuffer.allocate(_pixels.data(), static_cast<int>(_pixels.size() * sizeof(float)));
    _spectrumBuffer.release();

    // Bind compute shader and dispatch to GPU
    _computeProgram->bind();
    _computeProgram->setUniformValue("minDb", minDb);
    _computeProgram->setUniformValue("maxDb", maxDb);
    _computeProgram->setUniformValue("spectrumLength", static_cast<int>(_pixels.size()));
    _computeProgram->setUniformValue("traceOpacity", static_cast<float>(opacity));

    // Phase 3k: Shader-side gradient baking - pass gradient preset to compute shader
    _computeProgram->setUniformValue("gradientPreset", _shaderGradientPreset);
    {
        QVector4D stopData[16];
        const int stopCount = static_cast<int>(_waterfallCustomStops.size());
        for (int i = 0; i < stopCount && i < 16; ++i) {
            const auto& s = _waterfallCustomStops[i];
            stopData[i] = QVector4D(s.r / 255.0f, s.g / 255.0f, s.b / 255.0f, static_cast<float>(s.offset));
        }
        _computeProgram->setUniformValue("customStopCount", stopCount);
        _computeProgram->setUniformValueArray("customStops", stopData, 16);
    }

    // Bind spectrum data buffer (SSBO, binding 0)
    _spectrumBuffer.bind();
    f->glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, _spectrumBuffer.bufferId());

    // Bind spectrum texture for compute shader writes (binding 0)
    _spectrumTexture->bind();
    f->glBindImageTexture(0, _spectrumTexture->textureId(), 0, GL_FALSE, 0,
                         GL_WRITE_ONLY, GL_RGBA16F);

    // Dispatch compute shader: launch one thread per spectrum pixel
    // RTX 3060: 3584 CUDA cores, process 256 pixels per workgroup
    int groupSize = static_cast<int>((_pixels.size() + 255) / 256);
    f->glDispatchCompute(groupSize, 1, 1);

    // Synchronize after compute shader completes
    f->glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

    _computeProgram->release();
    // No doneCurrent() here - see this function's own header remarks.

    _pixelsChangedSinceUpload = false;
    _lastSpectrumUpdateMinDb = minDb;
    _lastSpectrumUpdateMaxDb = maxDb;
    _lastSpectrumUpdateOpacity = opacity;
    _lastSpectrumUpdateGradientPreset = _shaderGradientPreset;
    _lastSpectrumUpdateStopsVersion = _customStopsVersion;
}

void OpenGLSpectrumRenderer::resizeGL(int w, int h) {
    // Viewport is managed in paintGL. resizeGL just updates the device size.
    Q_UNUSED(w);
    Q_UNUSED(h);
}

void OpenGLSpectrumRenderer::paintGL() {
    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();
    f->glClear(GL_COLOR_BUFFER_BIT);

    // Phase 3i: Detailed frame time breakdown tracking
    static int frameCount = 0;
    static double alphaFrameMetrics = 0.05; // 5% smoothing for moving average

    qint64 frameStartTime = QDateTime::currentMSecsSinceEpoch();
    qint64 checkpointTime = frameStartTime;

    // BUGFIX/CHANGE (08-15): This used to split its own viewport 60/40
    // (spectrum trace top, an internal GPU-rendered waterfall bottom) -
    // fully redundant with the SEPARATE, always-live WaterfallWidget
    // MainWindow already places below this widget in the real layout (fed
    // every tick regardless of GPU toggle - see main_window.cpp's own
    // OnMeterTimerTick). That internal split also meant the new
    // spectrum/waterfall QSplitter (user: "pull up or down the height of
    // the waterfall display") only resized this widget's OUTER box, not the
    // trace within it - dragging the splitter never actually changed how
    // much of THIS widget's own area the trace occupied, since the 60/40
    // split was hardcoded here independent of the splitter. Removing the
    // internal split so the trace fills the FULL widget makes the splitter
    // apply directly to the trace too, and drops the duplicate/wasted
    // internal waterfall compute+render work.
    int widgetHeight = height();

    // Phase 2b: Update spectrum texture via compute shader, then render
    UpdateSpectrumTexture();
    qint64 afterComputeTime = QDateTime::currentMSecsSinceEpoch();
    _frameMetrics.computeShaderMs = afterComputeTime - checkpointTime;
    checkpointTime = afterComputeTime;

    // Trace now fills the entire widget - see this function's own remarks above.
    // The viewport is in device pixels: width()/height() are logical, so at 125 percent Windows scaling the trace filled only 80 percent
    // of the widget (2026-11-02).
    const qreal dpr = devicePixelRatioF();
    // The trace is drawn above the frequency ruler's strip at the bottom (GL counts the viewport from the bottom).
    f->glViewport(0, qRound(RulerZoneHeightPixels() * dpr), qRound(width() * dpr), qRound(TraceAreaHeight() * dpr));
    RenderBackground(); // see this method's own header remarks (opengl_spectrum_renderer.hpp) - must be drawn before the (translucent) trace fill
    RenderBackgroundImage(); // the receiver's own background picture, between the gradient and the trace
    RenderSpectrum();
    qint64 afterSpectrumTime = QDateTime::currentMSecsSinceEpoch();
    _frameMetrics.spectrumRenderMs = afterSpectrumTime - checkpointTime;
    checkpointTime = afterSpectrumTime;

    RenderGrid();
    qint64 afterGridTime = QDateTime::currentMSecsSinceEpoch();
    _frameMetrics.gridRenderMs = afterGridTime - checkpointTime;
    checkpointTime = afterGridTime;

    RenderTuningLine();
    qint64 afterTuningTime = QDateTime::currentMSecsSinceEpoch();
    _frameMetrics.tuningLineMs = afterTuningTime - checkpointTime;
    checkpointTime = afterTuningTime;

    // Internal waterfall rendering removed - see this function's own remarks
    // above. _frameMetrics.waterfallRenderMs stays 0 (field kept for the
    // existing profiling struct/log line rather than restructuring those).
    qint64 afterWaterfallTime = checkpointTime;
    _frameMetrics.waterfallRenderMs = 0.0;

    // Phase 3i: Calculate total frame time and FPS
    qint64 frameEndTime = afterWaterfallTime;
    _frameMetrics.totalMs = frameEndTime - frameStartTime;
    _frameMetrics.fps = _frameMetrics.totalMs > 0.001 ? 1000.0 / _frameMetrics.totalMs : 0.0;

    // Moving average for smoothed metrics
    _avgFrameMetrics.computeShaderMs = _avgFrameMetrics.computeShaderMs * (1.0 - alphaFrameMetrics) + _frameMetrics.computeShaderMs * alphaFrameMetrics;
    _avgFrameMetrics.spectrumRenderMs = _avgFrameMetrics.spectrumRenderMs * (1.0 - alphaFrameMetrics) + _frameMetrics.spectrumRenderMs * alphaFrameMetrics;
    _avgFrameMetrics.gridRenderMs = _avgFrameMetrics.gridRenderMs * (1.0 - alphaFrameMetrics) + _frameMetrics.gridRenderMs * alphaFrameMetrics;
    _avgFrameMetrics.tuningLineMs = _avgFrameMetrics.tuningLineMs * (1.0 - alphaFrameMetrics) + _frameMetrics.tuningLineMs * alphaFrameMetrics;
    _avgFrameMetrics.waterfallRenderMs = _avgFrameMetrics.waterfallRenderMs * (1.0 - alphaFrameMetrics) + _frameMetrics.waterfallRenderMs * alphaFrameMetrics;
    _avgFrameMetrics.totalMs = _avgFrameMetrics.totalMs * (1.0 - alphaFrameMetrics) + _frameMetrics.totalMs * alphaFrameMetrics;
    _avgFrameMetrics.fps = _avgFrameMetrics.totalMs > 0.001 ? 1000.0 / _avgFrameMetrics.totalMs : 0.0;

    // Frequency axis labels via 2D painter overlay. Used to label the
    // bottom of this widget's own internal waterfall sub-region before the
    // 08-15 change above removed that internal split (this is the only
    // frequency-axis text this renderer ever drew - the CPU SpectrumWidget's
    // own PaintFrequencyRuler is a separate, unrelated implementation) - now
    // labels the bottom of the full widget instead, since the whole widget
    // is the trace. Still the widget's only frequency-axis readout; the
    // separate WaterfallWidget below it (see paintGL's own remarks) has none
    // of its own.
    // BUGFIX (08-15): No doneCurrent()/makeCurrent() around this - QPainter(this)
    // works directly within an already-current GL context inside paintGL() (Qt's
    // own documented pattern for mixing QPainter with QOpenGLWidget). Releasing
    // the context here was part of the same paintGL-context-lifecycle bug
    // described in UpdateSpectrumTexture's own remarks above.
    if (_waterfallRulerLabelsEnabled && _rulerMaxHz > _rulerMinHz && widgetHeight > 20) {
        // Switch to 2D painting for text rendering
        QPainter painter(this);
        // Ruler text matches the QPainter spectrum / TX meter ruler (SpectrumWidget::PaintFrequencyRuler): bold 10px,
        // gold labels with small grey tick marks (user, 2026-09-21: the main RX ruler should match the TX meter one).
        QFont rulerFont = painter.font();
        rulerFont.setPixelSize(10);
        rulerFont.setBold(true);
        painter.setFont(rulerFont);

        // Solid black backing band, 2026-09-05 (user: "can we have a black
        // filled background so the ruler text can be read") - this
        // renderer overlays the ruler text directly on top of the live
        // trace/background gradient (see this block's own "overlays the
        // ruler text directly" remarks below), so a bright background
        // preset or a tall trace passing behind the label row could wash
        // the white text out. Sized to the font's own line height plus a
        // little padding, same rationale as SpectrumWidget::
        // PaintFrequencyRuler's identical fix (spectrum_widget.cpp), just
        // without that widget's real reserved strip to piggyback on.
        const int rulerBandHeight = QFontMetrics(painter.font()).height() + 4;
        // Band-plan colour bar, 2026-09-28 (user: "add band markers to the
        // rulers i need coloured bars to show ssb, data etc") - a real
        // reserved slice BELOW the existing tick/label band (rulerBandHeight
        // itself, and every tick/label y-coordinate below, is unchanged) -
        // see SpectrumWidget::PaintBandSegments (spectrum_widget.cpp) for
        // the CPU twin this mirrors.
        // Grown 5 -> 13, 2026-09-28 (user: "i see the different colours
        // just no labels") - see SpectrumWidget::PaintBandSegments's own
        // identical remarks (spectrum_widget.cpp) for why. Promoted to a
        // class member (kBandSegmentBarHeight) the same day - see
        // RulerZoneHeightPixels's own header remarks for why.
        const int totalRulerHeight = rulerBandHeight + kBandSegmentBarHeight;
        const int rulerTop = widgetHeight - totalRulerHeight;   // below the trace, next to the waterfall
        painter.fillRect(0, rulerTop, width(), totalRulerHeight, Qt::black);
        PaintBandSegments(painter, rulerTop + rulerBandHeight, kBandSegmentBarHeight);
        const QColor rulerLabelColor(0xFF, 0xD8, 0x70);
        painter.setPen(rulerLabelColor);

        double visibleSpan = _rulerMaxHz - _rulerMinHz;
        double tickStep = ChooseNiceTickStepHz(visibleSpan, 6);
        double firstTick = std::ceil(_rulerMinHz / tickStep) * tickStep;

        // Frequency labels drawn at the TOP of the widget, 2026-09-04
        // (user: "can the frequency ruler be moved to the top of the
        // spectrum display like a known-good reference implementation") - was widgetHeight-12 (bottom).
        // This renderer's CPU twin (SpectrumWidget::paintEvent) reserves a
        // real top strip and shifts the whole trace down into it; that
        // approach isn't safely portable here without also re-deriving
        // every NDC/pixel calculation in RenderSpectrum/RenderGrid/
        // RenderTuningLine and the DX-spot overlay just below (all sized
        // against the FULL widgetHeight) - so this renderer instead
        // overlays the ruler text directly at the top, unchanged
        // trace/grid beneath it, matching a known-good reference implementation's own real look (its
        // ruler sits directly on the trace background, not in a separate
        // margin) at a fraction of the risk.
        int labelY = rulerTop + 12;
        for (double hz = firstTick; hz <= _rulerMaxHz; hz += tickStep) {
            double fraction = (hz - _rulerMinHz) / visibleSpan;
            int xPixel = static_cast<int>(width() * fraction);

            // Plain decimal MHz, precision scaled to the tick step - matches
            // SpectrumWidget::FormatRulerLabel exactly (spectrum_widget.cpp,
            // this renderer's CPU twin), 2026-09-06 (user: "why is the
            // frequency ruler showing the frequencies as 14.3m etc it should
            // be in this format 14.235 etc"). The old "%1M"/"%1k" format was
            // hardcoded to 1 decimal regardless of zoom level - at a tightly
            // zoomed-in span, adjacent ticks a few kHz apart could even
            // round to the exact same displayed text.
            int decimals = tickStep >= 1000 ? 3 : tickStep >= 100 ? 4 : tickStep >= 10 ? 5 : 6;
            QString freqText = QString::number(hz / 1'000'000.0, 'f', decimals);

            // Center text on frequency tick
            QFontMetrics fm(painter.font());
            int textWidth = fm.horizontalAdvance(freqText);
            painter.setPen(QPen(QColor(0x90, 0x90, 0x90), 1));
            painter.drawLine(xPixel, rulerTop + rulerBandHeight - 7, xPixel, rulerTop + rulerBandHeight - 2);
            painter.setPen(rulerLabelColor);
            painter.drawText(xPixel - textWidth / 2, labelY, freqText);
        }

        painter.end();
    }

    // DX Cluster spot labels, 2026-08-27 - GPU renderer's own twin of
    // SpectrumWidget::paintEvent's identical overlay (see its own
    // remarks). Same QPainter-on-QOpenGLWidget pattern as the frequency-
    // ruler labels just above (no makeCurrent/doneCurrent needed - see
    // that block's own BUGFIX remarks). Fixed top row, 2026-08-28 (user:
    // "the spots on the spectrum can you move those to the top of the
    // spectrum display") - was previously anchored to the live trace
    // height (yNdc/frac math, now removed); kept identical to
    // SpectrumWidget's own twin (spectrum_widget.cpp) so both renderers
    // place spots the same way.
    _spotFollower.BeginFrame(QDateTime::currentMSecsSinceEpoch());
    ForgetPaintedSpots();
    if (!_dxSpots.empty() && _rulerMaxHz > _rulerMinHz) PaintSpotOverlay(_dxSpots, GetSpotTextColor(), TraceAreaHeight());
    // Digital-mode (FT8/FT4/WSPR) decode markers, 2026-10-02 - GPU
    // renderer's own twin of SpectrumWidget::paintEvent's identical
    // extension (see its own remarks, spectrum_widget.cpp). Same bright
    // green as the globe widget's own digital-spot markers.
    if (!_digitalSpots.empty() && _rulerMaxHz > _rulerMinHz) {
        PaintSpotOverlay(_digitalSpots, QColor(77, 243, 101), TraceAreaHeight());
    }

    frameCount++;
    if (frameCount % 60 == 0) {
        // Log detailed metrics every 60 frames (1 sec at 60 FPS)
        qDebug() << QString("GPU Frame Profiling (FPS: %1)").arg(_avgFrameMetrics.fps, 0, 'f', 1);
        qDebug() << QString("  Compute: %1ms | Spectrum: %2ms | Grid: %3ms | Tuning: %4ms | Waterfall: %5ms | Total: %6ms")
            .arg(_avgFrameMetrics.computeShaderMs, 0, 'f', 2)
            .arg(_avgFrameMetrics.spectrumRenderMs, 0, 'f', 2)
            .arg(_avgFrameMetrics.gridRenderMs, 0, 'f', 2)
            .arg(_avgFrameMetrics.tuningLineMs, 0, 'f', 2)
            .arg(_avgFrameMetrics.waterfallRenderMs, 0, 'f', 2)
            .arg(_avgFrameMetrics.totalMs, 0, 'f', 2);
    }
}

QColor OpenGLSpectrumRenderer::GetTraceColorFromSettings() const {
    // Mirrors SpectrumWidget::GetTraceColor exactly - same qApp property,
    // same preset table - so the GPU and CPU renderers always agree and
    // both live-update from the same GUI Settings controls.
    QString preset = Rx2AwareProperty("SpectrumTracePreset", "SpectrumTracePresetRx2").toString();
    if (preset.isEmpty()) preset = "Bright Green";

    QColor color;
    if (preset == "Cyan") color = QColor(0, 255, 255);
    else if (preset == "Yellow") color = QColor(255, 255, 0);
    else if (preset == "White") color = QColor(255, 255, 255);
    else if (preset == "Custom") {
        // User-defined trace color - see SpectrumWidget::GetTraceColor's own remarks.
        QString customName = Rx2AwareProperty("SpectrumTraceCustomColor", "SpectrumTraceCustomColorRx2").toString();
        color = customName.isEmpty() ? QColor(255, 200, 0) : QColor(customName);
    }
    else color = QColor(60, 255, 60); // Bright Green (default)

    int opacityPercent = 100;
    QVariant opacityVar = qApp->property("SpectrumTraceOpacity");
    if (opacityVar.isValid()) opacityPercent = std::clamp(opacityVar.toInt(), 1, 100);
    color.setAlpha((opacityPercent * 255) / 100);
    return color;
}

QColor OpenGLSpectrumRenderer::GetFillColorFromSettings() const {
    // Mirrors SpectrumWidget::GetSpectrumFillColor exactly - same qApp
    // property, same preset table, same base alpha (110/255). A library
    // gradient (SpectrumGradientSelectedId) is handled directly in
    // RenderSpectrum's own per-column loop via LerpGradientStops, not a
    // single color - see RenderSpectrum's own remarks - so it never
    // reaches here.
    QString preset = Rx2AwareProperty("SpectrumGradientPreset", "SpectrumGradientPresetRx2").toString();
    if (preset.isEmpty()) preset = "Classic Green";

    if (preset == "Blue") return QColor(0, 100, 255, 110);
    if (preset == "Fire") return QColor(255, 140, 0, 110);
    if (preset == "Purple") return QColor(180, 0, 255, 110);
    return QColor(0, 220, 0, 110); // Classic Green (default/fallback)
}

QColor OpenGLSpectrumRenderer::GetRxFilterBarColor() const {
    // Mirrors SpectrumWidget::GetRxFilterBarColor exactly - see that
    // class's own header remarks (spectrum_widget.hpp) for the full
    // 2026-09-05 history.
    return RxBandwidthBarColor(_isRx2); // RX2 has its own color setting, following RX1's until set (spectrum_grid_style.hpp)
}

QColor OpenGLSpectrumRenderer::GetTxFilterBarColor() const {
    QString colorName = qApp->property("TxFilterBarColor").toString();
    QColor color(colorName);
    return color.isValid() ? color : QColor(255, 165, 0);
}

QFont OpenGLSpectrumRenderer::GetSpotFont() const {
    // Mirrors SpectrumWidget::GetSpotFont exactly - see that class's own
    // header remarks (spectrum_widget.hpp) for the full 2026-09-05
    // history. Falls back to Courier 8pt, this renderer's own original
    // hardcoded value.
    QString family = qApp->property("SpotFontFamily").toString();
    QFont spotFont(family.isEmpty() ? "Courier" : family);
    QVariant sizeVar = qApp->property("SpotFontSize");
    spotFont.setPointSizeF(sizeVar.isValid() && sizeVar.toDouble() > 0 ? sizeVar.toDouble() : 8.0);
    return spotFont;
}

QColor OpenGLSpectrumRenderer::GetSpotTextColor() const {
    QString colorName = qApp->property("SpotTextColor").toString();
    QColor color(colorName);
    return color.isValid() ? color : QColor(0, 220, 255);
}

void OpenGLSpectrumRenderer::RenderBackground() {
    // See this method's own header remarks (opengl_spectrum_renderer.hpp)
    // for why this exists at all. Same read as SpectrumWidget::
    // PaintBackground: a real library gradient first, falling back to a
    // builtin preset's own stops.
    QString libraryBgId = Rx2AwareProperty("SpectrumBgGradientSelectedId", "SpectrumBgGradientSelectedIdRx2").toString();
    const CustomGradient* libraryBgGradient = libraryBgId.isEmpty()
        ? nullptr
        : CustomGradientLibrary::Instance().FindById(libraryBgId);

    std::vector<GradientStop> bgStops;
    if (libraryBgGradient) {
        bgStops = libraryBgGradient->stops;
    } else {
        QString preset = Rx2AwareProperty("SpectrumBgPresetName", "SpectrumBgPresetNameRx2").toString();
        if (preset.isEmpty()) preset = "Black";
        bgStops = BuiltinSpectrumBgGradientStops(preset);
    }
    std::sort(bgStops.begin(), bgStops.end(),
        [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
    if (bgStops.size() < 2) return; // degenerate - leave glClear's own black in place

    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();

    // One combined GL_TRIANGLE_STRIP spanning the FULL viewport width (no
    // per-column variation needed - unlike the trace fill, this gradient
    // is uniform across x), left/right vertex pair per stop, ordered top
    // to bottom. offset 0.0 = top (yNdc=+1), offset 1.0 = bottom
    // (yNdc=-1) - same orientation QGradient::ObjectBoundingMode's
    // QPointF(0,0)->QPointF(0,1) gives the CPU widget.
    QVector<float> bgVerts;
    bgVerts.reserve(static_cast<qsizetype>(bgStops.size()) * 12);
    for (const auto& s : bgStops) {
        float yNdc = 1.0f - 2.0f * static_cast<float>(std::clamp(s.offset, 0.0, 1.0));
        float r = s.r / 255.0f, g = s.g / 255.0f, b = s.b / 255.0f;
        bgVerts << -1.0f << yNdc << r << g << b << 1.0f;
        bgVerts << 1.0f << yNdc << r << g << b << 1.0f;
    }

    _traceProgram->bind();
    if (!_bgBuffer.isCreated()) _bgBuffer.create();
    _bgBuffer.bind();
    _bgBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    _bgBuffer.allocate(bgVerts.constData(), bgVerts.size() * static_cast<int>(sizeof(float)));

    if (!_bgVAO.isCreated()) _bgVAO.create();
    _bgVAO.bind();
    f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
    f->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));
    f->glEnableVertexAttribArray(0);
    f->glEnableVertexAttribArray(1);
    f->glDrawArrays(GL_TRIANGLE_STRIP, 0, bgVerts.size() / 6);
    _bgVAO.release();

    // (The background picture is drawn by RenderBackgroundImage, called right after this.) Original note: SpectrumWidget::PaintBackground also supports a custom
    // background IMAGE (SpectrumBgImagePath) - deliberately NOT ported
    // here. Only the gradient was reported broken; scope this renderer's
    // fix to that until the image option is confirmed wanted on GPU too.
}

void OpenGLSpectrumRenderer::RenderBackgroundImage() {
    const SpectrumBgImageSetting setting = ReadSpectrumBgImageSetting(_isRx2);
    if (setting.path != _bgSettingPath) {   // whether it is a video is worked out once per file, not on every frame
        _bgSettingPath = setting.path;
        _bgSettingIsVideo = !setting.path.isEmpty() && VideoBackground::IsVideoFile(setting.path);
    }
    const bool isVideo = _bgSettingIsVideo;
    if (setting.path.isEmpty()) {
        if (_bgImageTexture) { delete _bgImageTexture; _bgImageTexture = nullptr; }
        _bgImageLoadedPath.clear();
        _bgVideo.reset();
        if (_bgVideoTimer) _bgVideoTimer->stop();
        return;
    }
    if (isVideo) {
        // Live wallpaper: join the (shared) decoder and upload each new frame to the texture. Frames are not flipped on the CPU; the
        // texture coordinates below are flipped instead.
        if (setting.path != _bgImageLoadedPath) {
            delete _bgImageTexture;
            _bgImageTexture = nullptr;
            _bgImageLoadedPath = setting.path;
            _bgVideo = VideoBackground::Acquire(setting.path);
            _bgVideoSequence = -1;
        }
        if (!_bgVideoTimer) {   // keep the picture moving even when no new spectrum data arrives to repaint it
            _bgVideoTimer = new QTimer(this);
            _bgVideoTimer->setInterval(33);
            connect(_bgVideoTimer, &QTimer::timeout, this, [this] { if (isVisible()) update(); });
        }
        if (!_bgVideoTimer->isActive()) _bgVideoTimer->start();
        if (!_bgVideo) return;
        const QImage frame = _bgVideo->Frame();
        if (frame.isNull()) return;   // nothing decoded yet (or the file cannot be played)
        if (!_bgImageTexture || _bgImageSize != frame.size()) {
            delete _bgImageTexture;
            _bgImageSize = frame.size();
            _bgImageTexture = new QOpenGLTexture(QOpenGLTexture::Target2D);
            _bgImageTexture->setSize(frame.width(), frame.height());
            _bgImageTexture->setFormat(QOpenGLTexture::RGBA8_UNorm);
            _bgImageTexture->setMipLevels(1);
            _bgImageTexture->allocateStorage(QOpenGLTexture::BGRA, QOpenGLTexture::UInt8);
            _bgImageTexture->setMinificationFilter(QOpenGLTexture::Linear);
            _bgImageTexture->setMagnificationFilter(QOpenGLTexture::Linear);
            _bgImageTexture->setWrapMode(QOpenGLTexture::ClampToEdge);
            _bgVideoSequence = -1;
        }
        if (_bgVideo->Sequence() != _bgVideoSequence) {
            _bgVideoSequence = _bgVideo->Sequence();
            _bgImageTexture->setData(QOpenGLTexture::BGRA, QOpenGLTexture::UInt8, frame.constBits());   // RGB32 is BGRA in memory
        }
    } else {
        _bgVideo.reset();
        if (_bgVideoTimer) _bgVideoTimer->stop();
        if (setting.path != _bgImageLoadedPath) {   // a new picture: (re)build the texture once
            delete _bgImageTexture;
            _bgImageTexture = nullptr;
            _bgImageLoadedPath = setting.path;
            const QImage image(setting.path);
            if (!image.isNull()) {
                _bgImageSize = image.size();
                _bgImageTexture = new QOpenGLTexture(image.convertToFormat(QImage::Format_RGBA8888).flipped(Qt::Vertical));   // GL's v axis points up
                _bgImageTexture->setMinificationFilter(QOpenGLTexture::Linear);
                _bgImageTexture->setMagnificationFilter(QOpenGLTexture::Linear);
                _bgImageTexture->setWrapMode(QOpenGLTexture::ClampToEdge);
            }
        }
    }
    if (!_bgImageTexture) return;

    if (!_imageProgram) {
        const char* vertexSrc = R"(
#version 330 core
layout(location = 0) in vec2 position;
layout(location = 1) in vec2 uv;
out vec2 vUv;
void main() {
    gl_Position = vec4(position, 0.0, 1.0);
    vUv = uv;
}
)";
        const char* fragmentSrc = R"(
#version 330 core
in vec2 vUv;
out vec4 FragColor;
uniform sampler2D tex;
uniform float opacity;
uniform float opaque;   // 1 for video frames: their fourth byte is not an alpha value
void main() {
    vec4 c = texture(tex, vUv);
    FragColor = vec4(c.rgb, mix(c.a, 1.0, opaque) * opacity);
}
)";
        _imageProgram = new QOpenGLShaderProgram(this);
        _imageProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, vertexSrc);
        _imageProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, fragmentSrc);
        if (!_imageProgram->link()) {
            qWarning() << "Background image program link failed:" << _imageProgram->log();
            delete _imageProgram;
            _imageProgram = nullptr;
            return;
        }
    }

    // Show the part of the picture that fills the display without stretching it (texture v is flipped, so v = 1 - image y / height).
    const QRectF src = CoverSourceRect(_bgImageSize, QSizeF(width(), TraceAreaHeight()));
    const float u0 = static_cast<float>(src.left() / _bgImageSize.width());
    const float u1 = static_cast<float>(src.right() / _bgImageSize.width());
    // Still pictures are uploaded flipped (v = 1 - y / height); video frames are uploaded as they are (v = y / height).
    const float vTop = static_cast<float>(isVideo ? src.top() / _bgImageSize.height() : 1.0 - src.top() / _bgImageSize.height());
    const float vBottom = static_cast<float>(isVideo ? src.bottom() / _bgImageSize.height() : 1.0 - src.bottom() / _bgImageSize.height());
    const float quad[] = {-1.0f, 1.0f, u0, vTop,   1.0f, 1.0f, u1, vTop,   -1.0f, -1.0f, u0, vBottom,   1.0f, -1.0f, u1, vBottom};

    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();
    _imageProgram->bind();
    if (!_imageBuffer.isCreated()) _imageBuffer.create();
    _imageBuffer.bind();
    _imageBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    _imageBuffer.allocate(quad, static_cast<int>(sizeof(quad)));
    if (!_imageVAO.isCreated()) _imageVAO.create();
    _imageVAO.bind();
    f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    f->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));
    f->glEnableVertexAttribArray(0);
    f->glEnableVertexAttribArray(1);
    f->glActiveTexture(GL_TEXTURE0);
    _bgImageTexture->bind(0);
    _imageProgram->setUniformValue("tex", 0);
    _imageProgram->setUniformValue("opacity", static_cast<float>(setting.opacity));
    _imageProgram->setUniformValue("opaque", isVideo ? 1.0f : 0.0f);
    f->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    _bgImageTexture->release();
    _imageVAO.release();
    _imageProgram->release();
}

void OpenGLSpectrumRenderer::RenderSpectrum() {
    // BUGFIX (08-15): This used to just paint the whole viewport as one
    // flat dB->color rectangle (sampling the compute shader's 1-row
    // spectrumTexture at every y), which never varied with signal height -
    // it looked "frozen" next to the waterfall (which genuinely does scroll
    // with new data via PushRow). A real spectrum analyzer trace varies
    // HEIGHT with dB, not just color - see SpectrumWidget::paintEvent's own
    // QPainterPath line (spectrum_widget.cpp), which this now replicates as
    // GPU vertex geometry: one line-strip vertex per pixel column at
    // y = f(dB), plus a triangle-strip fill from that line down to the
    // viewport floor (matching SpectrumWidget's own gradient-filled area
    // under the curve). Rebuilt every frame from the live _pixels data, same
    // as the CPU widget's own paintEvent.
    if (!_traceProgram || _pixels.empty()) return;

    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();

    const int w = width();
    if (w < 2) return;

    const QColor traceColor = GetTraceColorFromSettings();
    const float tr = static_cast<float>(traceColor.redF());
    const float tg = static_cast<float>(traceColor.greenF());
    const float tb = static_cast<float>(traceColor.blueF());
    const float ta = static_cast<float>(traceColor.alphaF());

    // Custom gradient library, 2026-08-15 (user: "we might be better to
    // just use the versions from my other c+ app and bin the ones we made
    // in this app" - the old fixed-4-stop "Custom" option is gone, replaced
    // by a real named library with arbitrary stop count/position - see
    // custom_gradient.hpp's own remarks).
    //
    // FIX, 2026-09-03: ported the CPU path's per-column vertical-stretch fix
    // (SpectrumWidget::paintEvent, QGradient::ObjectBoundingMode) here too -
    // see that function's own remarks for the full "too tight"/"horizontal
    // not vertical" history this closes out. This GPU path can't use
    // QGradient directly (no QPainter here), so it's built as real geometry
    // instead: each column emits ONE vertex per gradient stop (not just 2),
    // with each stop's own row-Y interpolated between THIS column's own
    // trace height and the floor by the stop's own offset - so a tall AND a
    // short column both show the complete multi-stop blend, just compressed
    // into whatever height each has. Rendered as (stopCount-1) separate
    // GL_TRIANGLE_STRIP bands (one per adjacent stop-pair, each spanning
    // every column) out of one combined buffer, replacing the old single
    // 2-vertex-per-column strip - see the draw-call site below for why
    // multiple bands instead of one.
    // Trace Color gradient (library): each line vertex is coloured by its own height (offset 0 = peak).
    const std::vector<GradientStop> traceGradientStops = SelectedTraceGradientStops(_isRx2);
    const QString librarySpectrumId = Rx2AwareProperty("SpectrumGradientSelectedId", "SpectrumGradientSelectedIdRx2").toString();
    const CustomGradient* libraryGradient = librarySpectrumId.isEmpty()
        ? nullptr
        : CustomGradientLibrary::Instance().FindById(librarySpectrumId);
    const bool customFill = (libraryGradient != nullptr);
    // 2026-09-04 (user: "the gradient fill for the spectrum looks ok but
    // can we have it use more different colours") - built-in presets now
    // supply real multi-hue stops too (BuiltinSpectrumGradientStops,
    // custom_gradient.hpp) instead of a single lightened/darkened hue, so
    // sortedCustomStops (and so multiStopFill below) is populated either
    // way, not just for a real library gradient.
    std::vector<GradientStop> sortedCustomStops = customFill
        ? libraryGradient->stops
        : BuiltinSpectrumGradientStops(Rx2AwareProperty("SpectrumGradientPreset", "SpectrumGradientPresetRx2").toString());
    std::sort(sortedCustomStops.begin(), sortedCustomStops.end(),
        [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
    const QColor fillColor = customFill ? QColor() : GetFillColorFromSettings();
    // Fallback-only (see multiStopFill's own remarks below - unreachable in
    // practice, both stop sources always have >=2 stops, kept as a defended
    // degenerate-case path).
    const QColor fillColorTop = fillColor.lighter(130);
    const QColor fillColorBottom = fillColor.darker(180);
    const float frTop = static_cast<float>(fillColorTop.redF());
    const float fgTop = static_cast<float>(fillColorTop.greenF());
    const float fbTop = static_cast<float>(fillColorTop.blueF());
    const float frBot = static_cast<float>(fillColorBottom.redF());
    const float fgBot = static_cast<float>(fillColorBottom.greenF());
    const float fbBot = static_cast<float>(fillColorBottom.blueF());
    const float fa = static_cast<float>(fillColor.alphaF());

    const float dbRange = _maxDb - _minDb;
    QVector<float> lineVerts;
    lineVerts.reserve(w * 6);

    // Real per-column multi-stop blend - always true in practice now (both
    // a real CustomGradient and BuiltinSpectrumGradientStops always have
    // >=2 stops), kept as a >=2 check rather than assumed, so a genuinely
    // degenerate gradient still falls back to the flat single-color path
    // below instead of an empty/invalid draw.
    const bool multiStopFill = sortedCustomStops.size() >= 2;
    const int stopCount = multiStopFill ? static_cast<int>(sortedCustomStops.size()) : 0;

    struct StopRow { float y, r, g, b; };
    std::vector<float> colX;
    std::vector<std::vector<StopRow>> colStopRows;
    QVector<float> fillVerts; // non-multi-stop path only (builtin preset or degenerate custom)
    if (multiStopFill) {
        colX.resize(w);
        colStopRows.assign(w, std::vector<StopRow>(stopCount));
    } else {
        fillVerts.reserve(w * 12);
    }

    // The trace is held below the frequency readout / signal meter rather than running up through them.
    const std::vector<float> overlayCaps = OverlayCapsNdc(this, w, TraceAreaHeight());
    for (int x = 0; x < w; ++x) {
        // Same nearest-index stretch-to-fit sampling as SpectrumWidget::paintEvent.
        size_t idx = _pixels.size() > 1
            ? static_cast<size_t>(x * (static_cast<double>(_pixels.size() - 1) / std::max(1, w - 1)))
            : 0;
        float db = std::clamp(_pixels[idx], _minDb, _maxDb);
        float frac = (db - _minDb) / dbRange; // 0 = noise floor, 1 = strongest signal
        float xNdc = -1.0f + 2.0f * (static_cast<float>(x) / static_cast<float>(w - 1));
        float yNdc = 2.0f * frac - 1.0f; // -1 = viewport floor, +1 = viewport top
        if (!overlayCaps.empty()) yNdc = std::min(yNdc, overlayCaps[static_cast<size_t>(x)]);

        if (!traceGradientStops.empty()) {
            const QColor c = LerpGradientStops(traceGradientStops, 1.0 - static_cast<double>(frac));
            lineVerts << xNdc << yNdc << static_cast<float>(c.redF()) << static_cast<float>(c.greenF()) << static_cast<float>(c.blueF()) << ta;
        } else {
            lineVerts << xNdc << yNdc << tr << tg << tb << ta;
        }

        if (multiStopFill) {
            colX[x] = xNdc;
            for (int s = 0; s < stopCount; ++s) {
                const auto& stop = sortedCustomStops[s];
                float t = static_cast<float>(std::clamp(stop.offset, 0.0, 1.0));
                // Fixed-height gradient (2026-10-20, user request): offset 0 is the top of the display and offset 1 the floor, the same at
                // every frequency, and each column shows the part of it under its own trace. A stop that sits above the trace is squashed
                // onto the trace line, coloured as the gradient is at that height, so only the part under the trace is visible.
                const float absY = 1.0f - 2.0f * t;
                float rowY = absY;
                float sr = stop.r / 255.0f, sg = stop.g / 255.0f, sb = stop.b / 255.0f;
                if (absY > yNdc) {
                    const QColor atTrace = LerpGradientStops(sortedCustomStops, std::clamp(static_cast<double>(1.0f - yNdc) / 2.0, 0.0, 1.0));
                    rowY = yNdc;
                    sr = static_cast<float>(atTrace.redF());
                    sg = static_cast<float>(atTrace.greenF());
                    sb = static_cast<float>(atTrace.blueF());
                }
                colStopRows[x][s] = {rowY, sr, sg, sb};
            }
        } else if (customFill) {
            QColor colFill = LerpGradientStops(sortedCustomStops, ApplyFillGradientGamma(frac));
            float cr = static_cast<float>(colFill.redF());
            float cg = static_cast<float>(colFill.greenF());
            float cb = static_cast<float>(colFill.blueF());
            fillVerts << xNdc << yNdc << cr << cg << cb << 0.43f; // ~110/255, matches other presets' fill alpha
            fillVerts << xNdc << -1.0f << cr << cg << cb << 0.0f;
        } else {
            // Fill: trace point (lighter color) paired with a floor point
            // (darker color), same alpha both ends - forms the same light-
            // top/dark-bottom vertical ramp as SpectrumWidget's own
            // QLinearGradient (2026-09-04 - see its own identical remarks).
            fillVerts << xNdc << yNdc << frTop << fgTop << fbTop << fa;
            fillVerts << xNdc << -1.0f << frBot << fgBot << fbBot << fa;
        }
    }

    // Flatten into band-major strip order: band i pairs stop row i with
    // stop row i+1 across every column (top/bottom-interleaved, exactly
    // like the 2-row fillVerts layout above, generalized to N rows) - one
    // GL_TRIANGLE_STRIP per band, issued as separate draw calls below out
    // of this SAME combined buffer (glDrawArrays' own `first` parameter
    // picks each band's slice - no need for multiple GPU buffers).
    QVector<float> multiStopFillVerts;
    if (multiStopFill) {
        multiStopFillVerts.reserve(static_cast<qsizetype>(w) * (stopCount - 1) * 2 * 6);
        for (int band = 0; band < stopCount - 1; ++band) {
            for (int x = 0; x < w; ++x) {
                const StopRow& rowA = colStopRows[x][band];
                const StopRow& rowB = colStopRows[x][band + 1];
                multiStopFillVerts << colX[x] << rowA.y << rowA.r << rowA.g << rowA.b << 0.43f;
                multiStopFillVerts << colX[x] << rowB.y << rowB.r << rowB.g << rowB.b << 0.43f;
            }
        }
    }

    _traceProgram->bind();

    // Filled area under the trace, drawn first so the trace line sits on top.
    if (!_traceFillBuffer.isCreated()) _traceFillBuffer.create();
    _traceFillBuffer.bind();
    _traceFillBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);

    if (!_traceFillVAO.isCreated()) _traceFillVAO.create();
    _traceFillVAO.bind();
    f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
    f->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));
    f->glEnableVertexAttribArray(0);
    f->glEnableVertexAttribArray(1);
    if (multiStopFill) {
        // One combined buffer holding every band; glDrawArrays' own `first`
        // parameter selects each band's own slice within it - avoids
        // needing (stopCount-1) separate GPU buffers for a count that
        // varies per user gradient.
        _traceFillBuffer.allocate(multiStopFillVerts.constData(), multiStopFillVerts.size() * static_cast<int>(sizeof(float)));
        const int vertsPerBand = 2 * w;
        for (int band = 0; band < stopCount - 1; ++band) {
            f->glDrawArrays(GL_TRIANGLE_STRIP, band * vertsPerBand, vertsPerBand);
        }
    } else {
        _traceFillBuffer.allocate(fillVerts.constData(), fillVerts.size() * static_cast<int>(sizeof(float)));
        f->glDrawArrays(GL_TRIANGLE_STRIP, 0, fillVerts.size() / 6);
    }
    _traceFillVAO.release();

    // Trace outline.
    if (!_traceLineBuffer.isCreated()) _traceLineBuffer.create();
    _traceLineBuffer.bind();
    _traceLineBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    _traceLineBuffer.allocate(lineVerts.constData(), lineVerts.size() * static_cast<int>(sizeof(float)));

    if (!_traceLineVAO.isCreated()) _traceLineVAO.create();
    _traceLineVAO.bind();
    f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
    f->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));
    f->glEnableVertexAttribArray(0);
    f->glEnableVertexAttribArray(1);
    f->glLineWidth(1.0f); // thinned 2026-09-04 (user: "why is the trace outline so thick") - matches SpectrumWidget's own CPU trace width
    f->glDrawArrays(GL_LINE_STRIP, 0, lineVerts.size() / 6);
    _traceLineVAO.release();

    // Active Peak Hold overlay, 2026-08-21 - see SetPeakHoldEnabled's own
    // remarks. Drawn AFTER (on top of) the live trace, fixed neutral pale
    // color (not the possibly-gradient-mapped trace color) so it reads as
    // clearly separate regardless of the user's own trace color choice -
    // same reasoning as SpectrumWidget::paintEvent's identical overlay.
    // Reuses this SAME _traceProgram (still bound) with a dedicated
    // buffer/VAO, same vertex layout (pos + per-vertex color) as the
    // trace line just drawn.
    if (_peakHoldEnabled && _peakHoldValues.size() == _pixels.size() && !_peakHoldValues.empty()) {
        QVector<float> peakVerts;
        peakVerts.reserve(w * 6);
        const std::vector<float> peakCaps = OverlayCapsNdc(this, w, TraceAreaHeight());
        for (int x = 0; x < w; ++x) {
            size_t idx = _peakHoldValues.size() > 1
                ? static_cast<size_t>(x * (static_cast<double>(_peakHoldValues.size() - 1) / std::max(1, w - 1)))
                : 0;
            float db = std::clamp(_peakHoldValues[idx], _minDb, _maxDb);
            float frac = (db - _minDb) / dbRange;
            float xNdc = -1.0f + 2.0f * (static_cast<float>(x) / static_cast<float>(w - 1));
            float yNdc = 2.0f * frac - 1.0f;
            if (!peakCaps.empty()) yNdc = std::min(yNdc, peakCaps[static_cast<size_t>(x)]);
            peakVerts << xNdc << yNdc << 1.0f << 1.0f << 1.0f << 0.63f; // white, ~160/255 alpha
        }

        if (!_peakHoldLineBuffer.isCreated()) _peakHoldLineBuffer.create();
        _peakHoldLineBuffer.bind();
        _peakHoldLineBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
        _peakHoldLineBuffer.allocate(peakVerts.constData(), peakVerts.size() * static_cast<int>(sizeof(float)));

        if (!_peakHoldLineVAO.isCreated()) _peakHoldLineVAO.create();
        _peakHoldLineVAO.bind();
        f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
        f->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));
        f->glEnableVertexAttribArray(0);
        f->glEnableVertexAttribArray(1);
        f->glLineWidth(1.0f);
        f->glDrawArrays(GL_LINE_STRIP, 0, peakVerts.size() / 6);
        _peakHoldLineVAO.release();
    }

    // Show Noise Floor overlay - see SetNoiseFloorEnabled's own remarks.
    // Just 2 vertices (a flat line spans the whole width at one dB level),
    // unlike Peak Hold's per-pixel line-strip above. Dashed-style isn't
    // available for GL_LINE_STRIP without extra shader work, so this
    // reads as "reference line" via color alone. User-customizable color,
    // 2026-08-21 (user: "add a custom colour user defined for the noise
    // floor level line") - same qApp property SpectrumWidget's own
    // PaintNoiseFloorLine reads, so both renderers always agree.
    if (_noiseFloorEnabled) {
        float db = std::clamp(static_cast<float>(_noiseFloorDb), _minDb, _maxDb);
        float frac = (db - _minDb) / dbRange;
        float yNdc = 2.0f * frac - 1.0f;
        QVariant noiseFloorColorVar = qApp->property("NoiseFloorLineColor");
        QColor noiseFloorColor =
            noiseFloorColorVar.isValid() ? QColor(noiseFloorColorVar.toString()) : QColor(0xE0, 0xA0, 0x20);
        if (!noiseFloorColor.isValid()) noiseFloorColor = QColor(0xE0, 0xA0, 0x20);
        float nfr = static_cast<float>(noiseFloorColor.redF());
        float nfg = static_cast<float>(noiseFloorColor.greenF());
        float nfb = static_cast<float>(noiseFloorColor.blueF());
        constexpr float kNoiseFloorAlpha = 0.78f; // matches SpectrumWidget's own fixed alpha=200/255
        QVector<float> noiseFloorVerts;
        noiseFloorVerts << -1.0f << yNdc << nfr << nfg << nfb << kNoiseFloorAlpha;
        noiseFloorVerts << 1.0f << yNdc << nfr << nfg << nfb << kNoiseFloorAlpha;

        if (!_noiseFloorLineBuffer.isCreated()) _noiseFloorLineBuffer.create();
        _noiseFloorLineBuffer.bind();
        _noiseFloorLineBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
        _noiseFloorLineBuffer.allocate(noiseFloorVerts.constData(), noiseFloorVerts.size() * static_cast<int>(sizeof(float)));

        if (!_noiseFloorLineVAO.isCreated()) _noiseFloorLineVAO.create();
        _noiseFloorLineVAO.bind();
        f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
        f->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));
        f->glEnableVertexAttribArray(0);
        f->glEnableVertexAttribArray(1);
        f->glLineWidth(1.0f);
        f->glDrawArrays(GL_LINE_STRIP, 0, noiseFloorVerts.size() / 6);
        _noiseFloorLineVAO.release();
    }

    _traceProgram->release();
}

double OpenGLSpectrumRenderer::ChooseNiceTickStepHz(double visibleSpanHz, int targetTickCount) {
    // Same algorithm as SpectrumWidget: 1/2/5 × power-of-10 for nice tick spacing
    if (visibleSpanHz <= 0 || targetTickCount < 1) return 1000.0;
    double rawStep = visibleSpanHz / targetTickCount;
    double magnitude = std::pow(10.0, std::floor(std::log10(rawStep)));
    double normalized = rawStep / magnitude;
    double niceNormalized = normalized <= 1.0 ? 1.0 : normalized <= 2.0 ? 2.0 : normalized <= 5.0 ? 5.0 : 10.0;
    return niceNormalized * magnitude;
}

void OpenGLSpectrumRenderer::PaintSpotOverlay(const std::vector<SpectrumSpot>& spots, const QColor& color,
                                                int widgetHeight) {
    QPainter spotPainter(this);
    spotPainter.setPen(QPen(color, 1));
    QFont spotFont = GetSpotFont();
    spotPainter.setFont(spotFont);
    QFontMetrics fm(spotFont);
    // Cleared below the ruler + band-plan bar, 2026-09-28 (user: "the
    // spots text displayed in the spectrum window needs adjusted so
    // as the spot labels dont land in the band data plan and
    // frequency ruler") - this renderer draws the ruler and spot
    // labels as two independent overlays directly on the trace (see
    // RulerZoneHeightPixels's own header remarks), so without this the
    // fixed `fm.height()+2` first-row position landed inside the
    // ruler/band-bar zone whenever that zone grew taller than a
    // single spot-label row (true again since the band-plan bar was
    // added on top of the ruler's own label row).
    int baseLabelY = SpotFirstBaselinePx(this, fm, fm.height() + 2);
    int rowHeight = fm.height() + 2;
    const float dbRange = _maxDb - _minDb;
    auto placements = ComputeDxSpotLabelLayout(spots, _rulerMinHz, _rulerMaxHz, width(), fm, DxLabelKeepClearRects(this), baseLabelY);
    if (SpotFollowSignal()) {
        const auto placed = _spotFollower.Place(placements, fm, baseLabelY, widgetHeight, DxLabelKeepClearRects(this),
            SpotSignalY(_pixels, _peakHoldEnabled ? &_peakHoldValues : nullptr, width(), widgetHeight, _minDb, _maxDb), &spots == &_dxSpots);
        NotePainted(placed, color, spotFont);
        PaintFollowedSpots(spotPainter, placed);
        return;
    }
    // Two-pass draw, 2026-08-28 (user first: "stacked row of spotted
    // call signs does the line need to show behind them all rather
    // than start the line below the last one listed", then
    // corrected: "no have the lines start below the last listed spot
    // in a row") - see SpectrumWidget::paintEvent's own identical fix
    // (spectrum_widget.cpp) for the full reasoning, mirrored here to
    // keep both renderers' spot layout in sync per this block's own
    // convention.
    for (const auto& p : placements) {
        int lineTopY = baseLabelY + p.tickStartRow * rowHeight + 2;
        // Tick stops at the trace itself, not a generic fixed depth
        // (2026-08-28 - user: "the lines on the spots in the spectrum
        // can then be made so they stop on the top of the traces").
        // Same dB->Y lookup SpectrumWidget's own twin uses - "the
        // whole widget is the trace" here (see this file's own
        // remarks above), so widgetHeight stands in for traceHeight.
        int tickBottomY = widgetHeight;
        if (!_pixels.empty()) {
            double fraction = std::clamp((p.freqHz - _rulerMinHz) / (_rulerMaxHz - _rulerMinHz), 0.0, 1.0);
            auto idx = static_cast<size_t>(fraction * static_cast<double>(_pixels.size() - 1));
            float db = std::isfinite(_pixels[idx]) ? std::clamp(_pixels[idx], _minDb, _maxDb) : _minDb;   // NaN would make the int cast undefined
            tickBottomY = static_cast<int>(widgetHeight - (db - _minDb) / dbRange * widgetHeight);
        }
        if (tickBottomY > lineTopY) PaintSpotLine(spotPainter, p.x, lineTopY, tickBottomY);   // a signal reaching above the names needs no line
        NotePainted({{p.freqHz, p.label, p.x, p.textX, p.textWidth, baseLabelY + p.row * rowHeight, lineTopY, tickBottomY, true, {}, p.newUntilMs}}, color, spotFont);
    }
    for (const auto& p : placements) {
        int labelY = baseLabelY + p.row * rowHeight;
        PaintSpotName(spotPainter, p, labelY);
    }
    spotPainter.end();
}

void OpenGLSpectrumRenderer::PaintBandSegments(QPainter& painter, int barTop, int barHeight) {
    // Same shared region-selector/data-table/colour convention as the CPU
    // twin - see SpectrumWidget::PaintBandSegments (spectrum_widget.cpp)
    // and BandPlanSegmentsForRegion's own remarks (radio_constants.hpp).
    QVariant regionVar = qApp->property("BandPlanRegion");
    auto region = static_cast<hl2::gui::BandPlanRegion>(regionVar.isValid() ? regionVar.toInt() : 0);

    const int w = width();
    if (w < 2 || _rulerMaxHz <= _rulerMinHz) return;
    const double spanHz = _rulerMaxHz - _rulerMinHz;

    QFont labelFont = painter.font();
    labelFont.setPixelSize(9);
    labelFont.setBold(true);
    QFontMetrics labelFm(labelFont);

    for (const auto& seg : hl2::gui::BandPlanSegmentsForRuler(region, _rulerMinHz, _rulerMaxHz)) {
        if (seg.HighHz <= _rulerMinHz || seg.LowHz >= _rulerMaxHz) continue;
        double loFraction = std::clamp((static_cast<double>(seg.LowHz) - _rulerMinHz) / spanHz, 0.0, 1.0);
        double hiFraction = std::clamp((static_cast<double>(seg.HighHz) - _rulerMinHz) / spanHz, 0.0, 1.0);
        int loX = static_cast<int>(loFraction * w);
        int hiX = static_cast<int>(hiFraction * w);
        if (hiX <= loX) continue;
        auto rgb = hl2::gui::BandSegmentModeColor(seg.Mode);
        painter.fillRect(loX, barTop, hiX - loX, barHeight, QColor(rgb[0], rgb[1], rgb[2]));

        // Mode label - see SpectrumWidget::PaintBandSegments's own
        // identical remarks (spectrum_widget.cpp) for why.
        QString label = seg.Label ? QString::fromLatin1(seg.Label) : hl2::gui::BandSegmentModeLabel(seg.Mode);
        int labelWidth = labelFm.horizontalAdvance(label);
        if (labelWidth + 6 <= hiX - loX) {
            painter.setFont(labelFont);
            painter.setPen(QColor(0xFF, 0xFF, 0xFF));
            int textX = loX + (hiX - loX - labelWidth) / 2;
            int textY = barTop + (barHeight + labelFm.ascent() - labelFm.descent()) / 2;
            painter.drawText(textX, textY, label);
        }
    }
}

int OpenGLSpectrumRenderer::SpotLabelsBottomPx() const {
    if (_dxSpots.empty() && _digitalSpots.empty()) return 0;
    const QFontMetrics fm(GetSpotFont());
    const int baseLabelY = SpotFirstBaselinePx(this, fm, fm.height() + 2);
    return std::max(SpotsBottomPx(this, _dxSpots, _rulerMinHz, _rulerMaxHz, width(), fm, baseLabelY),
                    SpotsBottomPx(this, _digitalSpots, _rulerMinHz, _rulerMaxHz, width(), fm, baseLabelY));
}

int OpenGLSpectrumRenderer::RulerZoneHeightPixels() const {
    if (!_waterfallRulerLabelsEnabled || _rulerMaxHz <= _rulerMinHz) return 0;
    // Same font/formula the ruler-paint block itself uses (paintGL) - kept
    // as an independent computation rather than caching the block's own
    // local `totalRulerHeight` across a frame, since this can be called
    // from the DX-spot block which runs as its own separate QPainter pass.
    QFont rulerFont;
    rulerFont.setPixelSize(10);
    rulerFont.setBold(true);
    return QFontMetrics(rulerFont).height() + 4 + kBandSegmentBarHeight;
}

void OpenGLSpectrumRenderer::RenderGrid() {
    // Phase 2c: Frequency grid + dB reference lines
    // Vertical frequency lines at tick positions + horizontal dB lines
    if (_rulerMaxHz <= _rulerMinHz) return; // No ruler active

    // BUGFIX (08-15): No makeCurrent()/doneCurrent() - called only from
    // paintGL() (directly, or via RenderTuningLine's fallback call below),
    // which already has the context current.
    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();

    // Create simple line shader if needed
    if (!_gridProgram) {
        const char* lineVertexSrc = R"(
#version 330 core
layout(location = 0) in vec2 position;
out vec4 vertexColor;

uniform vec4 lineColor;

void main() {
    gl_Position = vec4(position, 0.0, 1.0);
    vertexColor = lineColor;
}
)";

        const char* lineFragmentSrc = R"(
#version 330 core
in vec4 vertexColor;
out vec4 FragColor;

void main() {
    FragColor = vertexColor;
}
)";

        _gridProgram = new QOpenGLShaderProgram(this);
        _gridProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, lineVertexSrc);
        _gridProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, lineFragmentSrc);
        if (!_gridProgram->link()) {
            qWarning() << "Grid program link failed:" << _gridProgram->log();
            return;
        }
    }

    // Grid on/off control, 2026-08-15 (user: "the grid showing in the
    // spectrum have option to turn that on or off") - checked AFTER
    // ensuring _gridProgram exists above, since RenderTuningLine's own
    // fallback (`if (!_gridProgram) RenderGrid();`) still needs a real
    // program to bind even when the grid itself is hidden. Same qApp
    // property SpectrumWidget::paintEvent reads, so CPU/GPU stay in sync.
    QVariant gridEnabledVar = qApp->property("SpectrumGridEnabled");
    bool gridEnabled = gridEnabledVar.isValid() ? gridEnabledVar.toBool() : true;
    if (!gridEnabled) return;

    _gridProgram->bind();

    // Draw frequency grid lines (vertical)
    double visibleSpan = _rulerMaxHz - _rulerMinHz;
    double tickStep = ChooseNiceTickStepHz(visibleSpan, 6);
    double firstTick = std::ceil(_rulerMinHz / tickStep) * tickStep;

    // The grid starts below any button rows lying on the spectrum, and below the spot labels.
    const float gridTop = std::max(-1.0f, 1.0f - 2.0f * static_cast<float>(std::max(RowsBottomPx(this), SpotLabelsBottomPx())) / static_cast<float>(TraceAreaHeight()));

    QVector<float> lineVertices;
    for (double hz = firstTick; hz <= _rulerMaxHz; hz += tickStep) {
        double fraction = (hz - _rulerMinHz) / visibleSpan;
        float xPos = -1.0f + 2.0f * static_cast<float>(fraction);

        // Vertical line from the bottom to the top of the grid
        lineVertices << xPos << -1.0f;
        lineVertices << xPos << gridTop;
    }

    // Draw horizontal dB reference lines (every 20dB)
    float dbSpan = _maxDb - _minDb;
    for (int db = static_cast<int>(_minDb); db <= static_cast<int>(_maxDb); db += 20) {
        float yFraction = (db - _minDb) / dbSpan;
        float yPos = -1.0f + 2.0f * yFraction;
        if (yPos > gridTop) continue;

        lineVertices << -1.0f << yPos;
        lineVertices << 1.0f << yPos;
    }

    if (!lineVertices.isEmpty()) {
        if (!_gridLineBuffer.isCreated()) _gridLineBuffer.create();
        _gridLineBuffer.bind();
        _gridLineBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
        _gridLineBuffer.allocate(lineVertices.data(), static_cast<int>(lineVertices.size() * sizeof(float)));

        if (!_gridLineVAO.isCreated()) _gridLineVAO.create();
        _gridLineVAO.bind();
        f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
        f->glEnableVertexAttribArray(0);

        // Grid line color: dark gray, semi-transparent
        const QColor gridColor = SpectrumGridLineColor(); // Settings > Display grid color/opacity
        _gridProgram->setUniformValue("lineColor", QVector4D(gridColor.redF(), gridColor.greenF(), gridColor.blueF(), gridColor.alphaF()));
        f->glDrawArrays(GL_LINES, 0, lineVertices.size() / 2);

        _gridLineVAO.release();
    }

    _gridProgram->release();
}

void OpenGLSpectrumRenderer::RenderTuningLine() {
    // Phase 2c: Vertical tuning line overlay at tuned frequency
    if (_rulerMaxHz <= _rulerMinHz || _tunedHz < _rulerMinHz || _tunedHz > _rulerMaxHz) return;

    // BUGFIX (08-15): No makeCurrent()/doneCurrent() - called only from
    // paintGL(), which already has the context current.
    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();

    if (!_gridProgram) {
        RenderGrid(); // Ensure program is created
        return;
    }

    _gridProgram->bind();

    // RX passband shading, 2026-08-29 (audit finding) - SetRxFilterEdges
    // stored these values but nothing in this file ever drew them, a
    // silent feature regression specific to this renderer (SpectrumWidget's
    // own paintEvent has drawn this, always-on and unconditional unlike
    // TX's own opt-in checkbox, since 2026-08-16 - see that file's own
    // remarks). Same technique as the TX passband shading just below (a
    // single _gridProgram quad), teal color matching SpectrumWidget's own
    // QColor(0x3a, 0xd7, 0xd0, ...). Opacity now reads the same
    // "TxFilterOpacity" property/slider TX shading does, 2026-09-04 real
    // bug fix (user: "check the opacity slider is working for the
    // bandwidth filter") - this used to be a hardcoded 40/255 alpha,
    // completely ignoring the slider (which is the RX band's own only
    // opacity control too, despite the property's TX-specific name - see
    // its own read site just below for the full remarks).
    const int spotsBottom = SpotLabelsBottomPx();   // laid out once for everything below
    if (_rxFilterVisible && _rulerMaxHz > _rulerMinHz) {
        double spanHz = _rulerMaxHz - _rulerMinHz;
        double loHz = _tunedHz + _rxFilterLowOffsetHz;
        double hiHz = _tunedHz + _rxFilterHighOffsetHz;
        if (loHz < _rulerMaxHz && hiHz > _rulerMinHz) {
            double loFraction = std::clamp((loHz - _rulerMinHz) / spanHz, 0.0, 1.0);
            double hiFraction = std::clamp((hiHz - _rulerMinHz) / spanHz, 0.0, 1.0);
            if (!_rxPassbandBuffer.isCreated()) _rxPassbandBuffer.create();
            _rxPassbandBuffer.bind();
            _rxPassbandBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
            if (!_rxPassbandVAO.isCreated()) _rxPassbandVAO.create();
            _rxPassbandVAO.bind();
            f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
            f->glEnableVertexAttribArray(0);
            // Real bug fix, 2026-09-04 (user: "check the opacity slider is
            // working for the bandwidth filter") - was a hardcoded 40/255
            // alpha (see this block's own now-stale comment above claiming
            // "RX shading has no user-facing opacity slider... deliberately
            // doesn't read a qApp property") - same "TxFilterOpacity"
            // slider/property the TX passband just below already reads now
            // covers both, matching the slider's own generic "Bandwidth Bar
            // Opacity" label (see SpectrumWidget::paintEvent's own identical
            // CPU-side fix, spectrum_widget.cpp).
            const int rxOpacityPercent = RxBandwidthBarOpacityPercent(_isRx2);
            const QColor rxBarColor = GetRxFilterBarColor();
            _gridProgram->setUniformValue("lineColor", QVector4D(
                static_cast<float>(rxBarColor.redF()), static_cast<float>(rxBarColor.greenF()),
                static_cast<float>(rxBarColor.blueF()), rxOpacityPercent / 100.0f));
            // One quad per segment: nothing is shaded inside the frequency readout.
            for (const auto& seg : SplitBarAroundReadout(this, static_cast<int>(loFraction * width()), static_cast<int>(hiFraction * width()), spotsBottom)) {
                const float sx0 = -1.0f + 2.0f * static_cast<float>(seg.x0) / static_cast<float>(width());
                const float sx1 = -1.0f + 2.0f * static_cast<float>(seg.x1) / static_cast<float>(width());
                const float sTop = std::max(-1.0f, 1.0f - 2.0f * static_cast<float>(seg.topPx) / static_cast<float>(TraceAreaHeight()));
                const float rxPassbandVertices[] = {sx0, -1.0f, sx1, -1.0f, sx1, sTop, sx0, sTop};
                _rxPassbandBuffer.allocate(rxPassbandVertices, sizeof(rxPassbandVertices));
                f->glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
            }
            _rxPassbandVAO.release();
        }
    }

    // Position of tuning line
    double fraction = (_tunedHz - _rulerMinHz) / (_rulerMaxHz - _rulerMinHz);
    float xPos = -1.0f + 2.0f * static_cast<float>(fraction);

    // Tuning line vertices (bright yellow, full height)
    // Top stops below the frequency readout when it sits over the line.
    const int tuneTopPx = TuneLineTopPx(this, static_cast<int>(fraction * width()), spotsBottom);
    const float tuneTopY = std::max(-1.0f, 1.0f - 2.0f * static_cast<float>(tuneTopPx) / static_cast<float>(TraceAreaHeight()));
    float tuneVertices[] = {
        xPos, -1.0f,
        xPos, tuneTopY
    };

    if (!_tuneLineBuffer.isCreated()) _tuneLineBuffer.create();
    _tuneLineBuffer.bind();
    _tuneLineBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    _tuneLineBuffer.allocate(tuneVertices, sizeof(tuneVertices));

    if (!_tuneLineVAO.isCreated()) _tuneLineVAO.create();
    _tuneLineVAO.bind();
    f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    f->glEnableVertexAttribArray(0);

    // Bright yellow tuning line
    _gridProgram->setUniformValue("lineColor", QVector4D(1.0f, 1.0f, 0.0f, 0.8f));
    f->glDrawArrays(GL_LINE_STRIP, 0, 2);

    _tuneLineVAO.release();

    // Phase 2d: TX Filter Passband Shading
    // Semi-transparent orange overlay over TX filter edges
    if (_txFilterVisible && _rulerMaxHz > _rulerMinHz) {
        double spanHz = _rulerMaxHz - _rulerMinHz;
        double loHz = _tunedHz + _txFilterLowOffsetHz;
        double hiHz = _tunedHz + _txFilterHighOffsetHz;

        // Only render if passband is visible in current view
        if (loHz < _rulerMaxHz && hiHz > _rulerMinHz) {
            double loFraction = std::clamp((loHz - _rulerMinHz) / spanHz, 0.0, 1.0);
            double hiFraction = std::clamp((hiHz - _rulerMinHz) / spanHz, 0.0, 1.0);

            if (!_txPassbandBuffer.isCreated()) _txPassbandBuffer.create();
            _txPassbandBuffer.bind();
            _txPassbandBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);

            if (!_txPassbandVAO.isCreated()) _txPassbandVAO.create();
            _txPassbandVAO.bind();
            f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
            f->glEnableVertexAttribArray(0);

            // Orange passband shading, opacity control 2026-08-15 (user:
            // "settings/gui option for the bandwidth yellow bar opacity") -
            // reads the same live qApp property SpectrumWidget's own
            // passband fillRect reads, so both renderers stay in sync from
            // one GUI Settings slider.
            // Default unified to 24% (matches SpectrumWidget's own original
            // hardcoded 60/255 alpha) - this renderer's old default of 0.1
            // (10%) didn't actually match the CPU renderer's own default.
            int opacityPercent = 24;
            QVariant opacityVar = qApp->property("TxFilterOpacity");
            if (opacityVar.isValid()) opacityPercent = std::clamp(opacityVar.toInt(), 0, 100);
            const QColor txBarColor = GetTxFilterBarColor();
            _gridProgram->setUniformValue("lineColor", QVector4D(
                static_cast<float>(txBarColor.redF()), static_cast<float>(txBarColor.greenF()),
                static_cast<float>(txBarColor.blueF()), opacityPercent / 100.0f));
            // One quad per segment: nothing is shaded inside the frequency readout.
            for (const auto& seg : SplitBarAroundReadout(this, static_cast<int>(loFraction * width()), static_cast<int>(hiFraction * width()), spotsBottom)) {
                const float sx0 = -1.0f + 2.0f * static_cast<float>(seg.x0) / static_cast<float>(width());
                const float sx1 = -1.0f + 2.0f * static_cast<float>(seg.x1) / static_cast<float>(width());
                const float sTop = std::max(-1.0f, 1.0f - 2.0f * static_cast<float>(seg.topPx) / static_cast<float>(TraceAreaHeight()));
                const float passbandVertices[] = {sx0, -1.0f, sx1, -1.0f, sx1, sTop, sx0, sTop};
                _txPassbandBuffer.allocate(passbandVertices, sizeof(passbandVertices));
                f->glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
            }

            _txPassbandVAO.release();
        }
    }

    _gridProgram->release();
}

int OpenGLSpectrumRenderer::NoiseFloorLineYPixels() const {
    if (_maxDb <= _minDb) return TraceAreaHeight();
    float db = std::clamp(static_cast<float>(_noiseFloorDb), _minDb, _maxDb);
    float frac = (db - _minDb) / (_maxDb - _minDb);
    // RenderSpectrum's own yNdc = 2*frac-1 puts frac=1 (max) at the TOP of
    // the viewport (NDC +1) and frac=0 (min) at the bottom - Qt widget
    // pixel coordinates are the opposite (y=0 at top), hence (1-frac) here.
    return static_cast<int>((1.0f - frac) * TraceAreaHeight());
}

void OpenGLSpectrumRenderer::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {   // a right-click opens the options menu; it must not tune or drag (as the CPU spectrum)
        QOpenGLWidget::mousePressEvent(event);
        return;
    }
    // Show Noise Floor drag - see NoiseFloorDragged's own remarks. Same
    // "checked first, wins outright" precedence as SpectrumWidget's own
    // identical hit-test.
    if (_noiseFloorEnabled) {
        int lineY = NoiseFloorLineYPixels();
        if (std::abs(event->pos().y() - lineY) <= kNoiseFloorHitTolerancePixels) {
            _draggingNoiseFloor = true;
            return;
        }
    }
    _mouseDown = true;
    _dragMoved = false;
    _mouseDownPos = event->pos();
}

void OpenGLSpectrumRenderer::mouseMoveEvent(QMouseEvent* event) {
    if (_draggingNoiseFloor) {
        if (height() <= 0 || _maxDb <= _minDb) return;
        double frac = std::clamp(1.0 - static_cast<double>(event->pos().y()) / TraceAreaHeight(), 0.0, 1.0);
        double db = _minDb + frac * (_maxDb - _minDb);
        _noiseFloorDb = db;
        update();
        emit NoiseFloorDragged(db);
        return;
    }
    if (_scaleDragging) {
        emit ScaleDragged(event->pos().y() - _mouseDownPos.y(), false);
        return;
    }
    if (_mouseDown) {
        const QPoint moved = event->pos() - _mouseDownPos;
        if (std::abs(moved.x()) + std::abs(moved.y()) > kDragThresholdPixels) _dragMoved = true;
        if (StartsScaleDrag(moved.x(), moved.y())) {
            _scaleDragging = true;
            _dragMoved = true;
            setCursor(Qt::SizeVerCursor);
            emit ScaleDragged(0, true);
            emit ScaleDragged(moved.y(), false);
        }
    }
}

void OpenGLSpectrumRenderer::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QOpenGLWidget::mouseReleaseEvent(event);
        return;
    }
    if (_draggingNoiseFloor) {
        _draggingNoiseFloor = false;
        return;
    }
    if (_scaleDragging) {
        _scaleDragging = false;
        unsetCursor();
    }
    if (_mouseDown && !_dragMoved) {
        // DX spot click-to-tune, 2026-08-27 - see SpectrumWidget's own
        // identical check (mouseReleaseEvent) for the full remarks.
        if (auto spotFreqHz = HitTestDxSpot(event->pos())) {
            emit SpotTuneRequested(*spotFreqHz);
            _mouseDown = false;
            return;
        }
        double fractionX = static_cast<double>(event->pos().x()) / width();
        fractionX = std::clamp(fractionX, 0.0, 1.0);
        emit TuneRequested(fractionX);
    }
    _mouseDown = false;
}

std::optional<double> OpenGLSpectrumRenderer::HitTestDxSpot(const QPoint& pos) const {
    if (_dxSpots.empty() || _rulerMaxHz <= _rulerMinHz || width() <= 0) return std::nullopt;
    QFont spotFont = GetSpotFont();
    QFontMetrics fm(spotFont);
    if (SpotFollowSignal()) return _spotFollower.HitTest(pos, fm);
    constexpr int kHitToleranceX = 12;
    // Same Y as the paint block above - see its own 2026-09-28 remarks.
    int baseLabelY = SpotFirstBaselinePx(this, fm, fm.height() + 2);
    int rowHeight = fm.height() + 2;
    int widgetHeight = TraceAreaHeight();
    const float dbRange = _maxDb - _minDb;
    auto placements = ComputeDxSpotLabelLayout(_dxSpots, _rulerMinHz, _rulerMaxHz, width(), fm, DxLabelKeepClearRects(this), baseLabelY);
    for (const auto& p : placements) {
        if (std::abs(pos.x() - p.x) > kHitToleranceX) continue;
        int labelY = baseLabelY + p.row * rowHeight;
        // Matches paintGL's own per-spot tickBottomY (2026-08-28) - see
        // its remarks.
        int tickBottomY = widgetHeight;
        if (!_pixels.empty()) {
            double fraction = std::clamp((p.freqHz - _rulerMinHz) / (_rulerMaxHz - _rulerMinHz), 0.0, 1.0);
            auto idx = static_cast<size_t>(fraction * static_cast<double>(_pixels.size() - 1));
            float db = std::isfinite(_pixels[idx]) ? std::clamp(_pixels[idx], _minDb, _maxDb) : _minDb;   // NaN would make the int cast undefined
            tickBottomY = static_cast<int>(widgetHeight - (db - _minDb) / dbRange * widgetHeight);
        }
        if (pos.y() >= labelY - fm.height() - 4 && pos.y() <= tickBottomY + 4) return p.freqHz;
    }
    return std::nullopt;
}

void OpenGLSpectrumRenderer::wheelEvent(QWheelEvent* event) {
    int numSteps = static_cast<int>(event->angleDelta().y() / 120.0);
    if (numSteps == 0) return;
    // matches the reference implementation exactly, 2026-08-28 - see SpectrumWidget::
    // wheelEvent's own remarks. Connected in MainWindow::
    // EnsureOpenGLSpectrumWidget[2] as of 2026-09-04 - was emitting
    // correctly but had no listener until then (user: "tunning with the
    // mouse wheel is only working when i have the mouse over the actual
    // frequency readout"). No Shift-modifier handling here (unchanged
    // from before - this renderer's wheelEvent never had it).
    emit FrequencyStepRequested(numSteps, _baseStepHz);
}

bool OpenGLSpectrumRenderer::event(QEvent* event) {
    if (event->type() == QEvent::Gesture) {
        auto* gestureEvent = dynamic_cast<QGestureEvent*>(event);
        if (auto* pinch = gestureEvent->gesture(Qt::PinchGesture)) {
            HandlePinchGesture(dynamic_cast<QPinchGesture*>(pinch));
            return true;
        }
    }
    return QOpenGLWidget::event(event);
}

void OpenGLSpectrumRenderer::HandlePinchGesture(QPinchGesture* gesture) {
    if (!gesture) return;

    double zoomDelta = 0.0;
    if (gesture->changeFlags() & QPinchGesture::ScaleFactorChanged) {
        zoomDelta = gesture->scaleFactor() - 1.0;
    }

    double panDeltaFraction = 0.0;
    if (width() > 0) {
        QPointF delta = gesture->centerPoint() - gesture->lastCenterPoint();
        panDeltaFraction = delta.x() / width();
    }

    if (zoomDelta != 0.0 || panDeltaFraction != 0.0) {
        emit PinchZoomPanRequested(zoomDelta, panDeltaFraction);
    }
}

} // namespace hl2::gui
