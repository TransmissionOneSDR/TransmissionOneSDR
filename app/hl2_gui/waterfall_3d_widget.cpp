#include "waterfall_3d_widget.hpp"

#include <functional>
#include <algorithm>
#include <cmath>

#include <QApplication>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QOpenGLFunctions>
#include <QSurfaceFormat>
#include <QVariant>
#include <QVector3D>

#include "custom_gradient.hpp"
#include "waterfall_3d_decor.hpp"

namespace hl2::gui {

namespace {
struct RgbColor { uint8_t r, g, b; };

// Dedicated 3D-terrain gradient lookup, 2026-08-31 - REPLACES the original
// 2026-08-24 MeterGradientColor call (waterfall_3d_widget.cpp's own git
// history) which read whatever gradient the RX/TX meters elsewhere in the
// app happened to have selected. The user explicitly asked for "more/
// custom color gradients specific to the 3D mesh, independent of the
// existing 2D waterfall's own gradient system" - this reads its OWN qApp
// properties (Waterfall3DGradientSelectedId/Waterfall3DGradientPreset, set
// by MainWindow::OnWaterfall3DGradientChanged) instead, same "custom
// library wins if selected, otherwise a named built-in" precedent as
// MeterGradientColor/SpectrumWidget::GetSpectrumFillColor, just pointed at
// this widget's own selection and Waterfall3DBuiltinGradientStops's own
// presets (waterfall_3d_render_utils.hpp) instead of either of theirs.
//
// Offset convention flip (`1.0 - t`): see Waterfall3DBuiltinGradientStops's
// own remarks - offset 0.0 in a stop list means peak/loudest/tallest, the
// opposite of this function's own `t` parameter (0=floor/quiet,
// 1=peak/loud, matching this file's own dB->height convention throughout).
// The colours in use, looked up once: a row asks for hundreds of them, and finding the choice costs far more than blending it.
std::function<RgbColor(float)> Waterfall3DGradient(bool isRx2) {
    const auto at = [](float t) { return 1.0 - std::clamp(static_cast<double>(t), 0.0, 1.0); };
    const auto rgb = [](const QColor& c) { return RgbColor{static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue())}; };

    const QString libraryId = qApp->property(isRx2 ? "Waterfall3DGradientSelectedIdRx2" : "Waterfall3DGradientSelectedId").toString();
    if (!libraryId.isEmpty()) {
        if (const auto* gradient = CustomGradientLibrary::Instance().FindById(libraryId)) {
            return [stops = gradient->stops, at, rgb](float t) { return rgb(LerpGradientStopsUnsorted(stops, at(t))); };
        }
    }

    QString preset = qApp->property(isRx2 ? "Waterfall3DGradientPresetRx2" : "Waterfall3DGradientPreset").toString();
    if (preset.isEmpty()) preset = "Thermal"; // new default, see this rework's own header remarks on why

    return [stops = Waterfall3DBuiltinGradientStops(preset), at, rgb](float t) { return rgb(LerpGradientStops(stops, at(t))); };
}

RgbColor Waterfall3DGradientColor(float t, bool isRx2) { return Waterfall3DGradient(isRx2)(t); }
} // namespace

namespace {
Waterfall3DHistory::Palette Waterfall3DPalette(bool isRx2) {
    Waterfall3DHistory::Palette palette{};
    const auto gradient = Waterfall3DGradient(isRx2);
    for (size_t i = 0; i < palette.size(); ++i) {
        const RgbColor c = gradient(static_cast<float>(i) / 255.0f);
        palette[i] = {c.r, c.g, c.b};
    }
    return palette;
}
} // namespace

void Waterfall3DWidget::SetDbRange(float minDb, float maxDb) {
    if (minDb == _minDb && maxDb == _maxDb) return;
    _minDb = minDb;
    _maxDb = maxDb;
    if (!_historyTexture || _history.Empty()) return;
    const std::vector<std::uint8_t> pixels = _history.Pixels(_minDb, _maxDb, Waterfall3DPalette(_isRx2));
    try {
        makeCurrent();
    } catch (...) {
        qWarning() << "Waterfall3DWidget::SetDbRange: failed to make OpenGL context current";
        return;
    }
    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();
    f->glBindTexture(GL_TEXTURE_2D, _historyTexture->textureId());
    f->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kTextureCols, kTextureRows, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    f->glBindTexture(GL_TEXTURE_2D, 0);
    doneCurrent();
    update();
}

Waterfall3DWidget::Waterfall3DWidget(QWidget* parent) : QOpenGLWidget(parent) {
    setAttribute(Qt::WA_OpaquePaintEvent);   // it draws every pixel, so the panels behind need not be repainted on each frame
    setMinimumHeight(150);

    // 4x multisampling. A per-widget format: no other view is affected.
    QSurfaceFormat fmt;
    fmt.setSamples(4);
    setFormat(fmt);

    auto meshDims = ResolveMeshDimensions(_quality);
    _meshRows = meshDims.rows;
}

Waterfall3DWidget::~Waterfall3DWidget() {
    // Same context-lifecycle discipline as OpenGLSpectrumRenderer's own
    // destructor (see its own remarks on why the try/catch guard matters -
    // makeCurrent() can throw if the widget was never actually shown).
    // The base class destroys the context after this object is gone: the release must not be called from there.
    if (context()) disconnect(context(), nullptr, this, nullptr);
    ReleaseGl();
}

void Waterfall3DWidget::ReleaseGl() {
    if (!context()) return;
    try {
        makeCurrent();
    } catch (...) {
        return;
    }
    delete _terrainProgram;
    _terrainProgram = nullptr;
    delete _historyTexture;
    _historyTexture = nullptr;
    delete _spareTexture;
    _spareTexture = nullptr;
    if (_hologramBuffer.isCreated()) _hologramBuffer.destroy();
    if (_hologramVAO.isCreated()) _hologramVAO.destroy();
    _hologramVertexCount = 0;
    _glInitialized = false;
    doneCurrent();
}

void Waterfall3DWidget::initializeGL() {
    // Moving the view to another window destroys the context and calls this again with a new one (2026-12-11 audit).
    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &Waterfall3DWidget::ReleaseGl);

    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();
    f->glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    f->glEnable(GL_MULTISAMPLE); // no-op if the context didn't actually get MSAA samples, harmless either way

    CompileShaders();
    SetupMesh();

    _historyTexture = new QOpenGLTexture(QOpenGLTexture::Target2D);
    _historyTexture->setSize(kTextureCols, kTextureRows);
    _historyTexture->setFormat(QOpenGLTexture::RGBA8_UNorm);
    _historyTexture->allocateStorage(QOpenGLTexture::RGBA, QOpenGLTexture::UInt8);
    _historyTexture->setMinificationFilter(QOpenGLTexture::Linear);
    _historyTexture->setMagnificationFilter(QOpenGLTexture::Linear);
    _historyTexture->setWrapMode(QOpenGLTexture::ClampToEdge);

    // Start fully at the floor color, not garbage GPU memory - a real,
    // deterministic "quiet band" look on first paint before any row has
    // ever been pushed, rather than whatever bytes happened to be there.
    RgbColor floor = Waterfall3DGradientColor(0.0f, _isRx2); // t=0 -> floor/quietest, this file's own convention
    std::vector<uint8_t> blank(static_cast<size_t>(kTextureCols) * kTextureRows * 4);
    for (size_t i = 0; i < blank.size(); i += 4) {
        blank[i] = floor.r;
        blank[i + 1] = floor.g;
        blank[i + 2] = floor.b;
        blank[i + 3] = 0;
    }
    _historyTexture->setData(QOpenGLTexture::RGBA, QOpenGLTexture::UInt8, blank.data());
    if (!_history.Empty()) {   // a new context after a move: put the history back
        const std::vector<std::uint8_t> pixels = _history.Pixels(_minDb, _maxDb, Waterfall3DPalette(_isRx2));
        _historyTexture->setData(QOpenGLTexture::RGBA, QOpenGLTexture::UInt8, pixels.data());
    }

    // PushRow scrolls by way of this one: copying a texture onto an overlapping part of itself has no defined result.
    _spareTexture = new QOpenGLTexture(QOpenGLTexture::Target2D);
    _spareTexture->setSize(kTextureCols, kTextureRows);
    _spareTexture->setFormat(QOpenGLTexture::RGBA8_UNorm);
    _spareTexture->allocateStorage(QOpenGLTexture::RGBA, QOpenGLTexture::UInt8);
    _spareTexture->setMinificationFilter(QOpenGLTexture::Linear);   // without mipmaps the default filter leaves it incomplete
    _spareTexture->setMagnificationFilter(QOpenGLTexture::Linear);

    _glInitialized = true;
}

void Waterfall3DWidget::CompileShaders() {
    const char* vertexSrc = R"(
#version 330 core
layout(location = 0) in vec2 uv;

uniform sampler2D historyTex;
uniform float heightScale;
uniform float rowFraction; // historyDepthRows / kTextureRows - only sample the populated/visible part of the texture
uniform int styleMode;     // 3 = holographic, 4 = dots, 5 = stacked lines
uniform float horizonY;    // the floor's far edge, in clip space
uniform vec3 holoFoot;     // the colour at the foot of the streaks (from the terrain gradient)
uniform float holoHaze;    // how much the far rows fade, 0..1
uniform float holoLift;    // floor lift, 0..1
uniform float holoExposure;   // HologramExposure
uniform float holoRowStep;    // HologramRowStep
uniform float viewWidth;   // the view's width in screen pixels
uniform vec3 holoGrid;     // side wall colour

out vec3 vColor;

void main() {
    // Holographic: placed straight on the screen. Kind and depth come packed in uv.y (see HologramVertices).
    int kind = int(floor(uv.y * 0.5 + 0.25));   // v = kind * 2 + depth, depth 0..1
    float d = uv.y - float(kind) * 2.0;
    // Perspective: rows crowd together and everything shrinks towards the back.
    float farWidth = 0.62;   // kHologramFarWidth
    float scale = 1.0 / (1.0 + d * (1.0 / farWidth - 1.0));
    float back = (1.0 - scale) / (1.0 - farWidth);   // 0 front .. 1 back, along the screen
    float floorY = mix(-0.97, horizonY, back);
    float tall = heightScale * 1.25 * scale;
    float u = uv.x;
    float rise = 0.0;
    vec3 rgb = vec3(0.0);
    if (kind == 4) {
        // Stacked lines: one spectrum trace. It shows the strongest of all the history rows up to the next trace, so that a
        // short signal is not missed between two of them.
        float oneRow = 1.0 / 512.0;   // the history texture's rows
        int rows = clamp(int(ceil(rowFraction * 512.0 / 47.0)), 1, 12);   // 47 = kStackedLineCount - 1
        float level = 0.0;
        float at = 0.0;   // the strongest row, which also gives the colour
        for (int i = 0; i < rows; ++i) {
            float v = min(d * rowFraction + (float(i) + 0.5) * oneRow, rowFraction - 0.5 * oneRow);
            float here = texture(historyTex, vec2(u, v)).a * 1.8;
            if (i == 0 || here > level) { level = here; at = v; }
        }
        float start = 0.22 - 0.18 * holoLift;   // HologramSignalStart: floor lift
        float signalPart = clamp((level - start) / (1.8 - start), 0.0, 1.0);
        rise = pow(signalPart, 0.9) * tall;
        // The noise is a faint line in the foot colour; a signal takes its own colour and brightens with its height.
        vec3 colour = mix(holoFoot, texture(historyTex, vec2(u, at)).rgb, smoothstep(0.02, 0.20, signalPart));
        colour /= clamp(max(colour.r, max(colour.g, colour.b)), 0.25, 1.0);
        rgb = colour * (0.30 + 0.70 * pow(signalPart, 0.6)) * (1.0 - 0.45 * d) * (1.0 - holoHaze * d);
    } else if (kind >= 2) {
        // Grid. A rail's u carries its height: below 0 = left wall, above 1 = right wall.
        float railHeight = 1.0;
        if (u < 0.0) { railHeight = -u; u = 0.0; }
        else if (u > 1.0) { railHeight = u - 1.0; u = 1.0; }
        if (kind == 3) rise = railHeight * tall;   // the top rail is the top of the level range (see HologramDbAtHeight)
        rgb = holoGrid * 0.80 * (1.0 - 0.88 * d) * (1.0 - 0.3 * holoHaze * d);   // the receiver's accent colour, fading gently to the back
    } else {
        // In units of the colour range; the headroom (kHologramHeadroom) lets strong signals go on rising above its top.
        float level = texture(historyTex, vec2(u, d * rowFraction)).a * 1.8;
        float at = d * rowFraction;   // the history row this streak shows
        // With more history than drawn rows, look through every row up to the next one. Only a clear rise above this row's own
        // level is taken (a brief signal), so that the noise looks as it did.
        if (holoRowStep > 1.0) {
            float first = floor(d * rowFraction * 512.0);   // the history texture's rows
            float last = rowFraction * 512.0 - 0.5;
            int rows = min(int(ceil(holoRowStep)) + 1, 13);
            float peak = level;
            float peakAt = at;
            for (int i = 0; i < rows; ++i) {
                float v = min(first + float(i) + 0.5, last) / 512.0;
                float here = texture(historyTex, vec2(u, v)).a * 1.8;
                if (here > peak) { peak = here; peakAt = v; }
            }
            float rises = smoothstep(0.10, 0.22, peak - level);
            level = mix(level, peak, rises);
            if (rises > 0.5) at = peakAt;
        }
        // The nearest quarter is softened: with nothing in front of them, each small jump in the noise stood out there as an
        // upright tooth of a comb. Heights are evened out with the neighbours' (a clear peak, well above them, is left as it
        // is), and the very front is drawn a little fainter.
        float front = 1.0 - smoothstep(0.0, 0.25, d);
        if (front > 0.0) {
            float around = level;
            for (int i = 1; i <= 3; ++i) {
                float off = float(i) / 512.0;   // the history texture's columns
                around += (texture(historyTex, vec2(u - off, at)).a + texture(historyTex, vec2(u + off, at)).a) * 1.8;
            }
            around /= 7.0;
            level = mix(level, around, front * (1.0 - smoothstep(0.08, 0.22, level - around)));
        }
        float start = 0.22 - 0.18 * holoLift;   // HologramSignalStart: floor lift
        float signalPart = clamp((level - start) / (1.8 - start), 0.0, 1.0);
        float strength = pow(signalPart, 0.9);
        // The noise floor: a scatter of short dots, which moves with the data as the history scrolls.
        float chance = fract(sin(level * 917.31 + u * 413.17) * 43758.5453);
        bool dotHere = chance < level * 0.30 + 0.01;
        float size = signalPart > 0.0 ? strength * tall + 0.006 * scale : (dotHere ? 0.007 * scale : 0.0);
        if (kind == 1) rise = size;
        // Colours from the terrain gradient: its foot colour at the floor, the signal's own colour at the tip. Dark gradient
        // colours are brightened (hue kept), or they would not show as thin lines on black.
        vec3 colour = (kind == 1 && signalPart > 0.0) ? texture(historyTex, vec2(u, at)).rgb : holoFoot;
        colour /= clamp(max(colour.r, max(colour.g, colour.b)), 0.25, 1.0);
        // Many rows add up behind each other, so each line is faint; its foot fainter than its tip, which keeps it see-through.
        // Brightness rises faster than height at the weak end, so weak signals can be seen. (There is a streak on every pixel.)
        float glow = pow(signalPart, 0.5);
        float bright = signalPart > 0.0 ? (kind == 1 ? 0.22 + glow * 0.50 : 0.02 + glow * 0.07) : (dotHere ? 0.30 + level * 0.8 : 0.0);
        if (styleMode == 4) {
            // Dots: only a short mark at the top of each streak, in the signal's own colour. Some of the weaker ones are left
            // out (a fixed scatter) so that the view stays open; a clear signal keeps every one.
            float markLength = 0.018 * scale;
            float scatter = fract(sin(u * 7431.7 + d * 5179.3) * 24634.6345);
            bool shown = signalPart > 0.30 || (signalPart > 0.0 ? scatter < 0.20 + signalPart : dotHere);
            rise = shown ? (kind == 1 ? size : max(size - markLength, 0.0)) : 0.0;
            if (signalPart > 0.0) colour = texture(historyTex, vec2(u, at)).rgb;
            colour /= clamp(max(colour.r, max(colour.g, colour.b)), 0.25, 1.0);
            bright = shown ? (signalPart > 0.0 ? 0.40 + glow * 0.60 : 0.28 + level * 0.5) : 0.0;
        }
        rgb = colour * bright * holoExposure * (1.0 - 0.35 * front) * (1.0 - holoHaze * d);
    }
    float x = (u - 0.5) * 2.0 * scale;
    // Each streak on the middle of a screen pixel: see the same lines in shaders/waterfall3d_terrain.vert.
    if (kind < 2 && viewWidth > 0.0) x = (floor((x * 0.5 + 0.5) * viewWidth) + 0.5) / viewWidth * 2.0 - 1.0;
    gl_Position = vec4(x, floorY + rise, 0.5, 1.0);
    vColor = rgb;
}
)";

    const char* fragmentSrc = R"(
#version 330 core
in vec3 vColor;
out vec4 FragColor;

uniform float opacity;

void main() {   // the vertex shader did the colouring; the lines are added together
    FragColor = vec4(vColor, opacity);
}
)";

    _terrainProgram = new QOpenGLShaderProgram(this);
    _terrainProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, vertexSrc);
    _terrainProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, fragmentSrc);
    if (!_terrainProgram->link()) {
        qWarning() << "Waterfall3DWidget: terrain program link failed:" << _terrainProgram->log();
    }
}

void Waterfall3DWidget::SetupMesh() {
    // The lines are placed entirely in the vertex shader from (u, kind and depth), see HologramVertices. Rebuilt for a new
    // Quality preset and for a new view width (the streaks are spaced in screen pixels).
    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();
    _hologramBuiltWidth = qRound(width() * devicePixelRatioF());
    const std::vector<HologramVertex> hologram = Waterfall3DVertices(_meshStyle, HologramColumns(_quality), _meshRows, _hologramBuiltWidth);
    _hologramVertexCount = static_cast<int>(hologram.size());
    _builtStyle = _meshStyle;
    if (!_hologramVAO.isCreated()) _hologramVAO.create();
    _hologramVAO.bind();
    if (!_hologramBuffer.isCreated()) _hologramBuffer.create();
    _hologramBuffer.bind();
    _hologramBuffer.allocate(hologram.data(), static_cast<int>(hologram.size() * sizeof(HologramVertex)));
    f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(HologramVertex), nullptr);
    f->glEnableVertexAttribArray(0);
    _hologramVAO.release();
    _hologramBuffer.release();
}

void Waterfall3DWidget::SetQuality(Waterfall3DQuality quality) {
    if (quality == _quality) return;   // the mesh is already this one
    _quality = quality;
    auto dims = ResolveMeshDimensions(quality);
    _meshRows = dims.rows;
    if (!_glInitialized) return; // initializeGL hasn't run yet - it'll call SetupMesh itself using these members once it does
    try {
        makeCurrent();
    } catch (...) {
        qWarning() << "Waterfall3DWidget::SetQuality: failed to make OpenGL context current";
        return;
    }
    SetupMesh();
    doneCurrent();
    update();
}

void Waterfall3DWidget::SetHistoryDepthRows(int rows) {
    // Deliberately does NOT touch GL state at all - rowFraction is
    // recomputed from _historyDepthRows every paintGL call, and the
    // texture already holds kTextureRows worth of real history regardless
    // of how much of it is currently being displayed (PushRow always
    // shifts/writes the full capacity - see its own remarks). So widening
    // this just means paintGL starts sampling more of the SAME
    // already-populated buffer next frame - no makeCurrent() round-trip
    // needed, safe to call from a live slider on every tick.
    _historyDepthRows = std::clamp(rows, kMinHistoryRows, kTextureRows);
    update();
}

void Waterfall3DWidget::resizeGL(int, int) {}

void Waterfall3DWidget::PushRow(const std::vector<float>& row) {
    if (row.empty() || !_historyTexture) return;

    // Resample the incoming row (whatever length the caller's own
    // spectrum width is) to this texture's fixed column count - same
    // resampling as before the 2026-08-31 rework, just split into its own
    // pass now so SmoothRowValues (waterfall_3d_render_utils.hpp) can run
    // on the real dB values BEFORE they're mapped to color, not after.
    std::vector<float> columnDb = ResampleRowPeak(row, kTextureCols); // strongest value per column, so narrow signals survive the 3840 -> 512 fit
    if (_smoothingEnabled) columnDb = SmoothRowValues(columnDb, 1);
    _history.Push(columnDb);
    // Switched away from (the 2D waterfall is showing): keep the levels and leave the graphics card alone. The texture is
    // filled again from them on the next paint.
    if (!isVisible()) {
        _textureStale = true;
        return;
    }

    try {
        makeCurrent();
    } catch (...) {
        qWarning() << "Waterfall3DWidget::PushRow: failed to make OpenGL context current";
        return;
    }

    auto* f = QOpenGLContext::currentContext()->extraFunctions();

    // Shift existing rows back by one (row 0 -> row 1, ...), by way of the
    // spare texture, with no circular-buffer offset bookkeeping. Always
    // shifts the FULL texture capacity regardless of the user's own
    // History Depth setting - see SetHistoryDepthRows's own remarks for
    // why that's the right call (keeps this function simple and the two
    // settings fully decoupled).
    // glCopyImageSubData is OpenGL 4.3, and the start-up graphics check accepts 3.3: an older driver gets the whole history
    // uploaded again below instead (2026-12-11 audit).
    const bool canCopy = context()->format().version() >= qMakePair(4, 3);
    if (canCopy) {
        f->glCopyImageSubData(
            _historyTexture->textureId(), GL_TEXTURE_2D, 0, 0, 0, 0,
            _spareTexture->textureId(), GL_TEXTURE_2D, 0, 0, 0, 0,
            kTextureCols, kTextureRows - 1, 1);
        f->glCopyImageSubData(
            _spareTexture->textureId(), GL_TEXTURE_2D, 0, 0, 0, 0,
            _historyTexture->textureId(), GL_TEXTURE_2D, 0, 0, 1, 0,
            kTextureCols, kTextureRows - 1, 1);
    }


    std::vector<uint8_t> rowPixels(static_cast<size_t>(kTextureCols) * 4);
    const auto gradient = Waterfall3DGradient(_isRx2);
    for (int col = 0; col < kTextureCols; col++) {
        // A zero dB range or a NaN level would give NaN here; it is mapped to the floor colour instead of reaching the colour cast.
        float t = _maxDb > _minDb ? (columnDb[static_cast<size_t>(col)] - _minDb) / (_maxDb - _minDb) : 0.0f;
        t = std::isfinite(t) ? std::clamp(t, 0.0f, 1.0f) : 0.0f;
        RgbColor c = gradient(t);
        rowPixels[col * 4 + 0] = c.r;
        rowPixels[col * 4 + 1] = c.g;
        rowPixels[col * 4 + 2] = c.b;
        rowPixels[col * 4 + 3] = static_cast<uint8_t>(HologramLevel(columnDb[static_cast<size_t>(col)], _minDb, _maxDb) * 255.0f + 0.5f); // see Waterfall3DHistory::Pixels
    }

    f->glBindTexture(GL_TEXTURE_2D, _historyTexture->textureId());
    if (canCopy) {
        f->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kTextureCols, 1, GL_RGBA, GL_UNSIGNED_BYTE, rowPixels.data());
    } else {
        const std::vector<std::uint8_t> pixels = _history.Pixels(_minDb, _maxDb, Waterfall3DPalette(_isRx2));
        f->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kTextureCols, kTextureRows, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    }
    f->glBindTexture(GL_TEXTURE_2D, 0);

    doneCurrent();
    update();
}

void Waterfall3DWidget::paintGL() {
    QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();
    if (_glInitialized && (qRound(width() * devicePixelRatioF()) != _hologramBuiltWidth || _meshStyle != _builtStyle)) SetupMesh();
    f->glClearColor(0.0f, 0.0f, 0.0f, 1.0f);   // black: the glow has to stand out
    f->glClear(GL_COLOR_BUFFER_BIT);
    f->glViewport(0, 0, qRound(width() * devicePixelRatioF()), qRound(height() * devicePixelRatioF())); // device pixels, not logical (125 percent scaling drew it at 80 percent)

    if (!_terrainProgram || !_historyTexture || _hologramVertexCount == 0) return;
    if (_textureStale && !_history.Empty()) {   // rows arrived while hidden
        const std::vector<std::uint8_t> pixels = _history.Pixels(_minDb, _maxDb, Waterfall3DPalette(_isRx2));
        f->glBindTexture(GL_TEXTURE_2D, _historyTexture->textureId());
        f->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kTextureCols, kTextureRows, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        f->glBindTexture(GL_TEXTURE_2D, 0);
        _textureStale = false;
    }
    const float aspect = height() > 0 ? static_cast<float>(width()) / height() : 1.0f;

    _terrainProgram->bind();
    _terrainProgram->setUniformValue("heightScale", _heightScale);
    _terrainProgram->setUniformValue("rowFraction", static_cast<float>(_historyDepthRows) / kTextureRows);   // History Depth
    _terrainProgram->setUniformValue("historyTex", 0);
    _terrainProgram->setUniformValue("opacity", _opacity);
    _terrainProgram->setUniformValue("styleMode", Waterfall3DShaderMode(_meshStyle));
    _terrainProgram->setUniformValue("holoRowStep", HologramRowStep(_historyDepthRows, _meshRows));
    const RgbColor foot = Waterfall3DGradientColor(kHologramFootLevel, _isRx2);
    _terrainProgram->setUniformValue("holoFoot", QVector3D(foot.r / 255.0f, foot.g / 255.0f, foot.b / 255.0f));
    _terrainProgram->setUniformValue("holoHaze", _haze);
    _terrainProgram->setUniformValue("holoLift", _floorLift);
    _terrainProgram->setUniformValue("holoExposure", _meshStyle == Waterfall3DMeshStyle::Dots   // dots hardly overlap: no automatic dimming
        ? 1.0f : HologramExposure(_history.MeanSignalPart(_minDb, _maxDb, _floorLift), _heightScale));
    _terrainProgram->setUniformValue("viewWidth", static_cast<float>(qRound(width() * devicePixelRatioF())));
    _terrainProgram->setUniformValue("holoGrid", QVector3D(_gridColour.redF(), _gridColour.greenF(), _gridColour.blueF()));
    _terrainProgram->setUniformValue("horizonY", HologramHorizonY(_camera, aspect));
    _historyTexture->bind(0);

    // See-through: every line adds its light to what is behind it. The widget's own alpha stays solid.
    f->glDisable(GL_DEPTH_TEST);
    f->glEnable(GL_BLEND);
    f->glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
    _hologramVAO.bind();
    const int skip = _showWalls ? 0 : std::min(kHologramGridVertices, _hologramVertexCount);   // the walls come first in the list
    f->glDrawArrays(GL_LINES, skip, _hologramVertexCount - skip);
    _hologramVAO.release();
    f->glDisable(GL_BLEND);
    _terrainProgram->release();
}

} // namespace hl2::gui
