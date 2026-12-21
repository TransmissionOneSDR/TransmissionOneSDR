#include "qrhi_render_retry.hpp"
#include "qrhi_spectrum_renderer.hpp"
#include "scale_drag.hpp"
#include "spectrum_grid_style.hpp"
#include "gradient_utils.hpp"
#include "custom_gradient.hpp"
#include "radio_constants.hpp"
#include "spectrum_bg_image.hpp"

#include <QDateTime>
#include <QTimer>
#include <QMatrix4x4>
#include <QApplication>
#include <QMouseEvent>
#include <QGestureEvent>
#include <QPinchGesture>
#include <QSettings>
#include <QPainter>
#include <QFont>
#include <QFontMetrics>
#include <QFile>
#include <cmath>
#include <algorithm>

namespace hl2::gui {

namespace {
QShader LoadBakedShader(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning() << "QRhiSpectrumRenderer: failed to open baked shader" << path;
        return QShader();
    }
    return QShader::fromSerialized(f.readAll());
}
} // namespace

QRhiSpectrumRenderer::QRhiSpectrumRenderer(QWidget* parent, GpuRendererBackend backend)
    : QRhiWidget(parent), SpotSource(static_cast<const QWidget*>(this)) {
    setAttribute(Qt::WA_OpaquePaintEvent);   // it draws every pixel, so the panels behind need not be repainted on each frame
    setMinimumHeight(60);
    grabGesture(Qt::PinchGesture);
    // Phase 2 (2026-09-03) originally hardcoded Direct3D11 here and hit a
    // real finding, confirmed via Qt's own qt.rhi.* debug logging: a
    // QRhiWidget cannot use a different graphics API than whatever other
    // QOpenGLWidget-based widgets already in the SAME top-level window have
    // committed that window's compositor to ("The top-level window is
    // already using another graphics API for composition, 'OpenGL' is not
    // compatible with this widget" - renderFailed() fired every frame).
    // Phase 5 (2026-09-03) resolves this properly: MainWindow now only
    // constructs this widget with Direct3D11 when it has ALSO skipped
    // constructing every raw-OpenGL renderer (OpenGLSpectrumRenderer et
    // al.) for the whole window - see gpu_renderer_backend.hpp's own
    // remarks and a project note
    // 20260903 memory for the full investigation. `backend` defaults to
    // OpenGL for source compatibility with any caller that doesn't care.
    setApi(backend == GpuRendererBackend::Direct3D11 ? QRhiWidget::Api::Direct3D11 : QRhiWidget::Api::OpenGL);
    InstallRenderFailedRetry(this, "QRhiSpectrumRenderer");
}

QRhiSpectrumRenderer::~QRhiSpectrumRenderer() = default;

void QRhiSpectrumRenderer::CompilePipelines(QRhiCommandBuffer* cb) {
    if (_pipelineTriangleStrip) return; // already built - initialize() can run more than once

    QRhi* r = rhi();

    _clipCorrectionBuffer = r->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 64);
    _clipCorrectionBuffer->create();

    // resourceUpdate() doesn't need an active pass - applied immediately,
    // well before the first real render() call needs this buffer bound.
    QRhiResourceUpdateBatch* updates = r->nextResourceUpdateBatch();
    const QMatrix4x4 clipCorrect = r->clipSpaceCorrMatrix();
    updates->updateDynamicBuffer(_clipCorrectionBuffer, 0, 64, clipCorrect.constData());
    cb->resourceUpdate(updates);

    _srb = r->newShaderResourceBindings();
    _srb->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, _clipCorrectionBuffer),
    });
    _srb->create();

    const QShader vs = LoadBakedShader(QStringLiteral(":/shaders/shaders/spectrum_shape.vert.qsb"));
    const QShader fs = LoadBakedShader(QStringLiteral(":/shaders/shaders/spectrum_shape.frag.qsb"));

    QRhiVertexInputLayout inputLayout;
    inputLayout.setBindings({QRhiVertexInputBinding(sizeof(ShapeVertex))});
    inputLayout.setAttributes({
        QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float2, 0),
        QRhiVertexInputAttribute(0, 1, QRhiVertexInputAttribute::Float4, 2 * sizeof(float)),
    });

    QRhiGraphicsPipeline::TargetBlend blend;
    blend.enable = true; // matches the OpenGL version's glEnable(GL_BLEND)/glBlendFunc(SRC_ALPHA, ONE_MINUS_SRC_ALPHA)

    auto buildPipeline = [&](QRhiGraphicsPipeline::Topology topology) {
        QRhiGraphicsPipeline* pipeline = r->newGraphicsPipeline();
        pipeline->setTopology(topology);
        pipeline->setTargetBlends({blend});
        pipeline->setShaderStages({
            {QRhiShaderStage::Vertex, vs},
            {QRhiShaderStage::Fragment, fs},
        });
        pipeline->setVertexInputLayout(inputLayout);
        pipeline->setShaderResourceBindings(_srb);
        pipeline->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
        pipeline->create();
        return pipeline;
    };

    _pipelineTriangleStrip = buildPipeline(QRhiGraphicsPipeline::TriangleStrip);
    _pipelineLines = buildPipeline(QRhiGraphicsPipeline::Lines);
    _pipelineLineStrip = buildPipeline(QRhiGraphicsPipeline::LineStrip);

    // Background picture/video: own shader pair (position + uv, sampled texture) in the same render pass. The pipeline needs a
    // layout-compatible SRB at creation, so a 1x1 placeholder texture is bound until a real picture is uploaded.
    _imageUniformBuffer = r->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 80);
    _imageUniformBuffer->create();
    _imageVertexBuffer = r->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, 4 * 4 * sizeof(float));
    _imageVertexBuffer->create();
    _imageSampler = r->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                  QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
    _imageSampler->create();
    _imageTexture = r->newTexture(QRhiTexture::RGBA8, QSize(1, 1), 1, {});
    _imageTexture->create();
    _bgImageSize = QSize();
    _bgImageLoadedPath.clear();
    _bgVideoSequence = -1;
    _imageSrb = r->newShaderResourceBindings();
    _imageSrb->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, _imageUniformBuffer),
        QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, _imageTexture, _imageSampler),
    });
    _imageSrb->create();

    const QShader ivs = LoadBakedShader(QStringLiteral(":/shaders/shaders/spectrum_image.vert.qsb"));
    const QShader ifs = LoadBakedShader(QStringLiteral(":/shaders/shaders/spectrum_image.frag.qsb"));
    QRhiVertexInputLayout imageLayout;
    imageLayout.setBindings({QRhiVertexInputBinding(4 * sizeof(float))});
    imageLayout.setAttributes({
        QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float2, 0),
        QRhiVertexInputAttribute(0, 1, QRhiVertexInputAttribute::Float2, 2 * sizeof(float)),
    });
    _imagePipeline = r->newGraphicsPipeline();
    _imagePipeline->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    _imagePipeline->setTargetBlends({blend});
    _imagePipeline->setShaderStages({{QRhiShaderStage::Vertex, ivs}, {QRhiShaderStage::Fragment, ifs}});
    _imagePipeline->setVertexInputLayout(imageLayout);
    _imagePipeline->setShaderResourceBindings(_imageSrb);
    _imagePipeline->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
    _imagePipeline->create();
}

void QRhiSpectrumRenderer::initialize(QRhiCommandBuffer* cb) {
    CompilePipelines(cb);
}

void QRhiSpectrumRenderer::releaseResources() {
    delete _pipelineTriangleStrip; _pipelineTriangleStrip = nullptr;
    delete _pipelineLines; _pipelineLines = nullptr;
    delete _pipelineLineStrip; _pipelineLineStrip = nullptr;
    delete _srb; _srb = nullptr;
    delete _clipCorrectionBuffer; _clipCorrectionBuffer = nullptr;

    delete _imagePipeline; _imagePipeline = nullptr;
    delete _imageSrb; _imageSrb = nullptr;
    delete _imageTexture; _imageTexture = nullptr;
    delete _imageSampler; _imageSampler = nullptr;
    delete _imageVertexBuffer; _imageVertexBuffer = nullptr;
    delete _imageUniformBuffer; _imageUniformBuffer = nullptr;
    _bgImageLoadedPath.clear();   // the texture is gone: reload on the next render
    _bgImageSize = QSize();
    _bgVideoSequence = -1;

    delete _bgShape.buffer; _bgShape = {};
    delete _fillShape.buffer; _fillShape = {};
    delete _traceLineShape.buffer; _traceLineShape = {};
    delete _peakHoldLineShape.buffer; _peakHoldLineShape = {};
    delete _noiseFloorLineShape.buffer; _noiseFloorLineShape = {};
    delete _gridLinesShape.buffer; _gridLinesShape = {};
    delete _tuningLineShape.buffer; _tuningLineShape = {};
    delete _rxPassbandShape.buffer; _rxPassbandShape = {};
    delete _txPassbandShape.buffer; _txPassbandShape = {};
}

void QRhiSpectrumRenderer::EnsureBuffer(DynamicShape& shape, quint32 requiredBytes) {
    if (requiredBytes == 0) requiredBytes = sizeof(ShapeVertex);
    if (shape.buffer && shape.capacityBytes >= requiredBytes) return;
    delete shape.buffer;
    shape.capacityBytes = requiredBytes;
    shape.buffer = rhi()->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, requiredBytes);
    shape.buffer->create();
}

void QRhiSpectrumRenderer::PrepareShape(DynamicShape& shape, const std::vector<ShapeVertex>& verts,
                                         QRhiGraphicsPipeline* pipeline, QRhiResourceUpdateBatch* updates,
                                         std::vector<QueuedDraw>& drawList) {
    if (verts.empty() || !pipeline) return;
    const quint32 byteSize = static_cast<quint32>(verts.size() * sizeof(ShapeVertex));
    EnsureBuffer(shape, byteSize);
    updates->updateDynamicBuffer(shape.buffer, 0, byteSize, verts.data());
    drawList.push_back({shape.buffer, static_cast<quint32>(verts.size()), pipeline});
}

void QRhiSpectrumRenderer::IssueQueuedDraws(QRhiCommandBuffer* cb, const std::vector<QueuedDraw>& drawList) {
    for (const auto& d : drawList) {
        cb->setGraphicsPipeline(d.pipeline);
        cb->setShaderResources(d.isImage ? _imageSrb : _srb);
        const QRhiCommandBuffer::VertexInput vbinding(d.buffer, 0);
        cb->setVertexInput(0, 1, &vbinding);
        cb->draw(d.vertexCount, 1, d.firstVertex);
    }
}

void QRhiSpectrumRenderer::render(QRhiCommandBuffer* cb) {
    QRhiRenderTarget* rt = renderTarget();
    if (!rt) return;

    // All CPU-side vertex generation AND buffer-upload queuing happens
    // here, entirely before beginPass - see PrepareShape's own remarks for
    // why (QRhi forbids QRhiCommandBuffer::resourceUpdate() once a pass is
    // recording). The actual draw calls are collected into drawList and
    // issued afterward, inside the pass, via IssueQueuedDraws - this
    // preserves the original single-CPU-pass cost (no vertex math is ever
    // computed twice) while still moving the upload ahead of beginPass.
    QRhiResourceUpdateBatch* updates = rhi()->nextResourceUpdateBatch();
    std::vector<QueuedDraw> drawList;
    RenderBackground(updates, drawList);
    RenderBackgroundImage(updates, drawList);
    RenderSpectrum(updates, drawList);
    RenderGrid(updates, drawList);
    RenderTuningLine(updates, drawList);

    cb->beginPass(rt, QColor(0, 0, 0, 255), {}, updates);

    const QSize pixelSize = rt->pixelSize();
    // The trace is drawn above the frequency ruler's strip at the bottom (the viewport is counted from the bottom).
    const float rulerDevicePx = static_cast<float>(RulerZoneHeightPixels()) * static_cast<float>(pixelSize.height()) / static_cast<float>(std::max(1, height()));
    cb->setViewport(QRhiViewport(0, rulerDevicePx, static_cast<float>(pixelSize.width()),
                                 std::max(1.0f, static_cast<float>(pixelSize.height()) - rulerDevicePx)));

    IssueQueuedDraws(cb, drawList);

    cb->endPass();
}

QColor QRhiSpectrumRenderer::GetTraceColorFromSettings() const {
    // Mirrors SpectrumWidget::GetTraceColor / OpenGLSpectrumRenderer::
    // GetTraceColorFromSettings exactly - same qApp property, same preset
    // table, so all three renderers always agree.
    QString preset = Rx2AwareProperty("SpectrumTracePreset", "SpectrumTracePresetRx2").toString();
    if (preset.isEmpty()) preset = "Bright Green";

    QColor color;
    if (preset == "Cyan") color = QColor(0, 255, 255);
    else if (preset == "Yellow") color = QColor(255, 255, 0);
    else if (preset == "White") color = QColor(255, 255, 255);
    else if (preset == "Custom") {
        QString customName = Rx2AwareProperty("SpectrumTraceCustomColor", "SpectrumTraceCustomColorRx2").toString();
        color = customName.isEmpty() ? QColor(255, 200, 0) : QColor(customName);
    }
    else color = QColor(60, 255, 60);

    int opacityPercent = 100;
    QVariant opacityVar = qApp->property("SpectrumTraceOpacity");
    if (opacityVar.isValid()) opacityPercent = std::clamp(opacityVar.toInt(), 1, 100);
    color.setAlpha((opacityPercent * 255) / 100);
    return color;
}

QColor QRhiSpectrumRenderer::GetRxFilterBarColor() const {
    // Mirrors SpectrumWidget::GetRxFilterBarColor exactly - see that
    // class's own header remarks (spectrum_widget.hpp) for the full
    // 2026-09-05 history.
    return RxBandwidthBarColor(_isRx2); // RX2 has its own color setting, following RX1's until set (spectrum_grid_style.hpp)
}

QColor QRhiSpectrumRenderer::GetTxFilterBarColor() const {
    QString colorName = qApp->property("TxFilterBarColor").toString();
    QColor color(colorName);
    return color.isValid() ? color : QColor(255, 165, 0);
}

QFont QRhiSpectrumRenderer::GetSpotFont() const {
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

QColor QRhiSpectrumRenderer::GetSpotTextColor() const {
    QString colorName = qApp->property("SpotTextColor").toString();
    QColor color(colorName);
    return color.isValid() ? color : QColor(0, 220, 255);
}

QColor QRhiSpectrumRenderer::GetFillColorFromSettings() const {
    QString preset = Rx2AwareProperty("SpectrumGradientPreset", "SpectrumGradientPresetRx2").toString();
    if (preset.isEmpty()) preset = "Classic Green";

    if (preset == "Blue") return QColor(0, 100, 255, 110);
    if (preset == "Fire") return QColor(255, 140, 0, 110);
    if (preset == "Purple") return QColor(180, 0, 255, 110);
    return QColor(0, 220, 0, 110);
}

void QRhiSpectrumRenderer::RenderBackgroundImage(QRhiResourceUpdateBatch* updates, std::vector<QueuedDraw>& drawList) {
    if (!_imagePipeline) return;
    const SpectrumBgImageSetting setting = ReadSpectrumBgImageSetting(_isRx2);
    if (setting.path.isEmpty()) {
        _bgImageLoadedPath.clear();
        _bgImageSize = QSize();
        _bgVideo.reset();
        if (_bgVideoTimer) _bgVideoTimer->stop();
        return;
    }
    const bool isVideo = VideoBackground::IsVideoFile(setting.path);
    QImage upload;   // RGBA8888 pixels to put into the texture this frame (null = keep what is there)
    if (setting.path != _bgImageLoadedPath) {   // a new picture or video: start over
        _bgImageLoadedPath = setting.path;
        _bgImageSize = QSize();   // nothing to draw until the new pixels are uploaded
        _bgVideoSequence = -1;
        _bgVideo.reset();
        if (isVideo) {
            _bgVideo = VideoBackground::Acquire(setting.path);
        } else {
            const QImage image(setting.path);
            if (!image.isNull()) upload = image.convertToFormat(QImage::Format_RGBA8888);
        }
    }
    if (isVideo) {
        if (!_bgVideoTimer) {   // keep the picture moving even when no new spectrum data arrives to repaint it
            _bgVideoTimer = new QTimer(this);
            _bgVideoTimer->setInterval(33);
            connect(_bgVideoTimer, &QTimer::timeout, this, [this] { if (isVisible()) update(); });
        }
        if (!_bgVideoTimer->isActive()) _bgVideoTimer->start();
        if (_bgVideo && _bgVideo->Sequence() != _bgVideoSequence) {
            const QImage frame = _bgVideo->Frame();
            if (!frame.isNull()) {   // null = nothing decoded yet, or the file cannot be played
                _bgVideoSequence = _bgVideo->Sequence();
                upload = frame.convertToFormat(QImage::Format_RGBA8888);   // RGB32 frames become fully opaque here
            }
        }
    } else {
        _bgVideo.reset();
        if (_bgVideoTimer) _bgVideoTimer->stop();
    }

    if (!upload.isNull()) {
        if (upload.size() != _bgImageSize) {   // first picture, or a different size: new texture, and the SRB must point at it
            delete _imageTexture;
            _imageTexture = rhi()->newTexture(QRhiTexture::RGBA8, upload.size(), 1, {});
            _imageTexture->create();
            _bgImageSize = upload.size();
            _imageSrb->setBindings({
                QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, _imageUniformBuffer),
                QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, _imageTexture, _imageSampler),
            });
            _imageSrb->create();
        }
        updates->uploadTexture(_imageTexture, upload);
    }
    if (_bgImageSize.isEmpty()) return;   // bad file, or the first video frame has not arrived yet

    // Show the part of the picture that fills the display without stretching it; texture v = 0 is the image's top row.
    const QRectF src = CoverSourceRect(_bgImageSize, QSizeF(width(), TraceAreaHeight()));
    const float u0 = static_cast<float>(src.left() / _bgImageSize.width());
    const float u1 = static_cast<float>(src.right() / _bgImageSize.width());
    const float vTop = static_cast<float>(src.top() / _bgImageSize.height());
    const float vBottom = static_cast<float>(src.bottom() / _bgImageSize.height());
    const float quad[] = {-1.0f, 1.0f, u0, vTop,   1.0f, 1.0f, u1, vTop,   -1.0f, -1.0f, u0, vBottom,   1.0f, -1.0f, u1, vBottom};
    updates->updateDynamicBuffer(_imageVertexBuffer, 0, sizeof(quad), quad);

    float ubo[20] = {};
    const QMatrix4x4 clipCorrect = rhi()->clipSpaceCorrMatrix();
    std::copy(clipCorrect.constData(), clipCorrect.constData() + 16, ubo);
    ubo[16] = static_cast<float>(setting.opacity);
    updates->updateDynamicBuffer(_imageUniformBuffer, 0, sizeof(ubo), ubo);

    QueuedDraw draw{_imageVertexBuffer, 4, _imagePipeline};
    draw.isImage = true;
    drawList.push_back(draw);
}

void QRhiSpectrumRenderer::RenderBackground(QRhiResourceUpdateBatch* updates, std::vector<QueuedDraw>& drawList) {
    // Port of OpenGLSpectrumRenderer::RenderBackground (opengl_spectrum_
    // renderer.cpp) - same read as SpectrumWidget::PaintBackground: a real
    // library gradient first, falling back to a builtin preset's own
    // stops. This Direct3D11-capable renderer never had this (2026-09-04
    // fix only reached the OpenGL renderer) - see
    // a project note for that gap.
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
    if (bgStops.size() < 2) return; // degenerate - leave beginPass's own opaque-black clear in place

    // One combined TriangleStrip spanning the full viewport width, left/
    // right vertex pair per stop, ordered top to bottom - offset 0.0 = top
    // (yNdc=+1), offset 1.0 = bottom (yNdc=-1), same orientation the
    // OpenGL version uses. Uniform across x (no per-column variation
    // needed, unlike the trace fill).
    std::vector<ShapeVertex> bgVerts;
    bgVerts.reserve(bgStops.size() * 2);
    for (const auto& s : bgStops) {
        float yNdc = 1.0f - 2.0f * static_cast<float>(std::clamp(s.offset, 0.0, 1.0));
        float r = s.r / 255.0f, g = s.g / 255.0f, b = s.b / 255.0f;
        bgVerts.push_back({-1.0f, yNdc, r, g, b, 1.0f});
        bgVerts.push_back({1.0f, yNdc, r, g, b, 1.0f});
    }
    PrepareShape(_bgShape, bgVerts, _pipelineTriangleStrip, updates, drawList);

    // NOTE: SpectrumWidget::PaintBackground also supports a custom
    // background IMAGE (SpectrumBgImagePath) - deliberately NOT ported
    // here, same scoping choice OpenGLSpectrumRenderer::RenderBackground
    // made (only the gradient was reported broken).
}

void QRhiSpectrumRenderer::RenderSpectrum(QRhiResourceUpdateBatch* updates, std::vector<QueuedDraw>& drawList) {
    // Faithful port of OpenGLSpectrumRenderer::RenderSpectrum - see that
    // function's own remarks (opengl_spectrum_renderer.cpp) for the full
    // "why a real trace line, not a flat color rectangle" history. Same
    // per-column math, same NDC convention (the vertex shader's clip-space
    // correction matrix handles the backend-specific Y-flip, not this CPU
    // code - these coordinates are computed exactly like the OpenGL
    // version's own, GL-convention NDC).
    if (_pixels.empty()) return;

    const int w = width();
    if (w < 2) return;

    const QColor traceColor = GetTraceColorFromSettings();
    const float tr = static_cast<float>(traceColor.redF());
    const float tg = static_cast<float>(traceColor.greenF());
    const float tb = static_cast<float>(traceColor.blueF());
    const float ta = static_cast<float>(traceColor.alphaF());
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

    // FIX, 2026-09-03: ported the CPU path's per-column vertical-stretch
    // fix here too - see SpectrumWidget::paintEvent's own remarks
    // (spectrum_widget.cpp) and OpenGLSpectrumRenderer::RenderSpectrum's
    // own remarks (opengl_spectrum_renderer.cpp, same fix, ported first)
    // for the full history. Same approach as the OpenGL version: real
    // per-stop geometry instead of a single per-column color pick, each
    // stop's row-Y interpolated between this column's own trace height and
    // the floor by the stop's own offset.
    const float dbRange = _maxDb - _minDb;
    std::vector<ShapeVertex> lineVerts;
    lineVerts.reserve(w);

    // Always true in practice now (both a real CustomGradient and
    // BuiltinSpectrumGradientStops always have >=2 stops), kept as a >=2
    // check so a genuinely degenerate gradient still falls back to the
    // flat single-color path instead of an empty/invalid draw.
    const bool multiStopFill = sortedCustomStops.size() >= 2;
    const int stopCount = multiStopFill ? static_cast<int>(sortedCustomStops.size()) : 0;

    struct StopRow { float y, r, g, b; };
    std::vector<float> colX;
    std::vector<std::vector<StopRow>> colStopRows;
    std::vector<ShapeVertex> fillVerts; // non-multi-stop path only
    if (multiStopFill) {
        colX.resize(w);
        colStopRows.assign(w, std::vector<StopRow>(stopCount));
    } else {
        fillVerts.reserve(w * 2);
    }

    // The trace is held below the frequency readout / signal meter rather than running up through them.
    const std::vector<float> overlayCaps = OverlayCapsNdc(this, w, TraceAreaHeight());
    for (int x = 0; x < w; ++x) {
        size_t idx = _pixels.size() > 1
            ? static_cast<size_t>(x * (static_cast<double>(_pixels.size() - 1) / std::max(1, w - 1)))
            : 0;
        float db = std::clamp(_pixels[idx], _minDb, _maxDb);
        float frac = (db - _minDb) / dbRange;
        float xNdc = -1.0f + 2.0f * (static_cast<float>(x) / static_cast<float>(w - 1));
        float yNdc = 2.0f * frac - 1.0f;
        if (!overlayCaps.empty()) yNdc = std::min(yNdc, overlayCaps[static_cast<size_t>(x)]);

        if (!traceGradientStops.empty()) {
            const QColor c = LerpGradientStops(traceGradientStops, 1.0 - static_cast<double>(frac));
            lineVerts.push_back({xNdc, yNdc, static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), ta});
        } else {
            lineVerts.push_back({xNdc, yNdc, tr, tg, tb, ta});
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
            fillVerts.push_back({xNdc, yNdc, cr, cg, cb, 0.43f});
            fillVerts.push_back({xNdc, -1.0f, cr, cg, cb, 0.0f});
        } else {
            // Lighter at top, darker at bottom, same alpha both ends -
            // 2026-09-04, see the fillColorTop/fillColorBottom computation
            // above for the full remarks.
            fillVerts.push_back({xNdc, yNdc, frTop, fgTop, fbTop, fa});
            fillVerts.push_back({xNdc, -1.0f, frBot, fgBot, fbBot, fa});
        }
    }

    if (multiStopFill) {
        // Flatten into band-major strip order (band i = stop row i paired
        // with stop row i+1 across every column) - one combined buffer,
        // uploaded once, with (stopCount-1) separate QueuedDraw entries
        // each picking their own band via firstVertex (see QueuedDraw's
        // own remarks, qrhi_spectrum_renderer.hpp) instead of one draw per
        // buffer - avoids needing a variable-length vector of DynamicShape
        // for a band count that varies per user gradient.
        std::vector<ShapeVertex> multiStopFillVerts;
        multiStopFillVerts.reserve(static_cast<size_t>(w) * (stopCount - 1) * 2);
        for (int band = 0; band < stopCount - 1; ++band) {
            for (int x = 0; x < w; ++x) {
                const StopRow& rowA = colStopRows[x][band];
                const StopRow& rowB = colStopRows[x][band + 1];
                multiStopFillVerts.push_back({colX[x], rowA.y, rowA.r, rowA.g, rowA.b, 0.43f});
                multiStopFillVerts.push_back({colX[x], rowB.y, rowB.r, rowB.g, rowB.b, 0.43f});
            }
        }
        const quint32 byteSize = static_cast<quint32>(multiStopFillVerts.size() * sizeof(ShapeVertex));
        EnsureBuffer(_fillShape, byteSize);
        updates->updateDynamicBuffer(_fillShape.buffer, 0, byteSize, multiStopFillVerts.data());
        const quint32 vertsPerBand = static_cast<quint32>(2 * w);
        for (int band = 0; band < stopCount - 1; ++band) {
            drawList.push_back({_fillShape.buffer, vertsPerBand, _pipelineTriangleStrip, band * vertsPerBand});
        }
    } else {
        PrepareShape(_fillShape, fillVerts, _pipelineTriangleStrip, updates, drawList);
    }
    PrepareShape(_traceLineShape, lineVerts, _pipelineLineStrip, updates, drawList);

    if (_peakHoldEnabled && _peakHoldValues.size() == _pixels.size() && !_peakHoldValues.empty()) {
        std::vector<ShapeVertex> peakVerts;
        peakVerts.reserve(w);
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
            peakVerts.push_back({xNdc, yNdc, 1.0f, 1.0f, 1.0f, 0.63f});
        }
        PrepareShape(_peakHoldLineShape, peakVerts, _pipelineLineStrip, updates, drawList);
    }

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
        constexpr float kNoiseFloorAlpha = 0.78f;
        std::vector<ShapeVertex> noiseFloorVerts = {
            {-1.0f, yNdc, nfr, nfg, nfb, kNoiseFloorAlpha},
            {1.0f, yNdc, nfr, nfg, nfb, kNoiseFloorAlpha},
        };
        PrepareShape(_noiseFloorLineShape, noiseFloorVerts, _pipelineLineStrip, updates, drawList);
    }
}

double QRhiSpectrumRenderer::ChooseNiceTickStepHz(double visibleSpanHz, int targetTickCount) {
    if (visibleSpanHz <= 0 || targetTickCount < 1) return 1000.0;
    double rawStep = visibleSpanHz / targetTickCount;
    double magnitude = std::pow(10.0, std::floor(std::log10(rawStep)));
    double normalized = rawStep / magnitude;
    double niceNormalized = normalized <= 1.0 ? 1.0 : normalized <= 2.0 ? 2.0 : normalized <= 5.0 ? 5.0 : 10.0;
    return niceNormalized * magnitude;
}

void QRhiSpectrumRenderer::PaintBandSegments(QPainter& painter, int barTop, int barHeight) {
    // Same shared region-selector/data-table/colour convention as the CPU
    // and OpenGL twins - see SpectrumWidget::PaintBandSegments
    // (spectrum_widget.cpp) and BandPlanSegmentsForRegion's own remarks
    // (radio_constants.hpp).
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

int QRhiSpectrumRenderer::SpotLabelsBottomPx() const {
    if (_dxSpots.empty() && _digitalSpots.empty()) return 0;
    const QFontMetrics fm(GetSpotFont());
    const int baseLabelY = SpotFirstBaselinePx(this, fm, fm.height() + 2);
    return std::max(SpotsBottomPx(this, _dxSpots, _rulerMinHz, _rulerMaxHz, width(), fm, baseLabelY),
                    SpotsBottomPx(this, _digitalSpots, _rulerMinHz, _rulerMaxHz, width(), fm, baseLabelY));
}

int QRhiSpectrumRenderer::RulerZoneHeightPixels() const {
    // QRhi twin of OpenGLSpectrumRenderer::RulerZoneHeightPixels - see its
    // own remarks (opengl_spectrum_renderer.cpp) for the full reasoning.
    if (!_waterfallRulerLabelsEnabled || _rulerMaxHz <= _rulerMinHz) return 0;
    QFont rulerFont;
    rulerFont.setPixelSize(10);
    rulerFont.setBold(true);
    return QFontMetrics(rulerFont).height() + 4 + kBandSegmentBarHeight;
}

void QRhiSpectrumRenderer::RenderGrid(QRhiResourceUpdateBatch* updates, std::vector<QueuedDraw>& drawList) {
    if (_rulerMaxHz <= _rulerMinHz) return;

    QVariant gridEnabledVar = qApp->property("SpectrumGridEnabled");
    bool gridEnabled = gridEnabledVar.isValid() ? gridEnabledVar.toBool() : true;
    if (!gridEnabled) return;

    const QColor gridColor = SpectrumGridLineColor(); // Settings > Display grid color/opacity
    const float gr = gridColor.redF(), gg = gridColor.greenF(), gb = gridColor.blueF(), ga = gridColor.alphaF();

    double visibleSpan = _rulerMaxHz - _rulerMinHz;
    double tickStep = ChooseNiceTickStepHz(visibleSpan, 6);
    double firstTick = std::ceil(_rulerMinHz / tickStep) * tickStep;

    // The grid starts below any button rows lying on the spectrum, and below the spot labels.
    const float gridTop = std::max(-1.0f, 1.0f - 2.0f * static_cast<float>(std::max(RowsBottomPx(this), SpotLabelsBottomPx())) / static_cast<float>(TraceAreaHeight()));

    std::vector<ShapeVertex> lineVerts;
    for (double hz = firstTick; hz <= _rulerMaxHz; hz += tickStep) {
        double fraction = (hz - _rulerMinHz) / visibleSpan;
        float xPos = -1.0f + 2.0f * static_cast<float>(fraction);
        lineVerts.push_back({xPos, -1.0f, gr, gg, gb, ga});
        lineVerts.push_back({xPos, gridTop, gr, gg, gb, ga});
    }

    float dbSpan = _maxDb - _minDb;
    for (int db = static_cast<int>(_minDb); db <= static_cast<int>(_maxDb); db += 20) {
        float yFraction = (db - _minDb) / dbSpan;
        float yPos = -1.0f + 2.0f * yFraction;
        if (yPos > gridTop) continue;
        lineVerts.push_back({-1.0f, yPos, gr, gg, gb, ga});
        lineVerts.push_back({1.0f, yPos, gr, gg, gb, ga});
    }

    PrepareShape(_gridLinesShape, lineVerts, _pipelineLines, updates, drawList);
}

// Triangle-strip vertices for a filter bar spanning [loFraction, hiFraction] of the width, split so nothing is shaded
// inside the frequency readout. Segments are joined with degenerate (zero-area) triangles so one strip draws them all.
std::vector<QRhiSpectrumRenderer::ShapeVertex> QRhiSpectrumRenderer::BarStripAroundReadout(double loFraction, double hiFraction, float r, float g, float b, float a, int minTopPx) const {
    std::vector<ShapeVertex> verts;
    const float w = static_cast<float>(std::max(1, width()));
    const float h = static_cast<float>(TraceAreaHeight());
    for (const auto& seg : SplitBarAroundReadout(this, static_cast<int>(loFraction * width()), static_cast<int>(hiFraction * width()), minTopPx)) {
        const float x0 = -1.0f + 2.0f * static_cast<float>(seg.x0) / w;
        const float x1 = -1.0f + 2.0f * static_cast<float>(seg.x1) / w;
        const float top = std::max(-1.0f, 1.0f - 2.0f * static_cast<float>(seg.topPx) / h);
        const ShapeVertex bl{x0, -1.0f, r, g, b, a}, br{x1, -1.0f, r, g, b, a}, tl{x0, top, r, g, b, a}, tr{x1, top, r, g, b, a};
        if (!verts.empty()) { verts.push_back(verts.back()); verts.push_back(bl); }
        verts.push_back(bl); verts.push_back(br); verts.push_back(tl); verts.push_back(tr);
    }
    return verts;
}

void QRhiSpectrumRenderer::RenderTuningLine(QRhiResourceUpdateBatch* updates, std::vector<QueuedDraw>& drawList) {
    if (_rulerMaxHz <= _rulerMinHz || _tunedHz < _rulerMinHz || _tunedHz > _rulerMaxHz) return;

    // RX passband shading - see OpenGLSpectrumRenderer::RenderTuningLine's
    // own remarks (opengl_spectrum_renderer.cpp) for the real reference color
    // sourcing.
    const int spotsBottom = SpotLabelsBottomPx();   // laid out once for everything below
    if (_rxFilterVisible && _rulerMaxHz > _rulerMinHz) {
        double spanHz = _rulerMaxHz - _rulerMinHz;
        double loHz = _tunedHz + _rxFilterLowOffsetHz;
        double hiHz = _tunedHz + _rxFilterHighOffsetHz;
        if (loHz < _rulerMaxHz && hiHz > _rulerMinHz) {
            double loFraction = std::clamp((loHz - _rulerMinHz) / spanHz, 0.0, 1.0);
            double hiFraction = std::clamp((hiHz - _rulerMinHz) / spanHz, 0.0, 1.0);
            // Real bug fix, 2026-09-04 (user: "check the opacity slider is
            // working for the bandwidth filter") - was a hardcoded 40/255
            // alpha; same "TxFilterOpacity" property/slider the TX passband
            // below already reads now covers this band too - see
            // OpenGLSpectrumRenderer's own identical fix (opengl_spectrum_
            // renderer.cpp) for the full remarks.
            const int rxOpacityPercent = RxBandwidthBarOpacityPercent(_isRx2);
            const QColor rxBarColor = GetRxFilterBarColor();
            const float rr = static_cast<float>(rxBarColor.redF());
            const float rg = static_cast<float>(rxBarColor.greenF());
            const float rb = static_cast<float>(rxBarColor.blueF());
            const float ra = rxOpacityPercent / 100.0f;
            // TriangleStrip order (BL, BR, TL, TR), not a fan - see this
            // class's own remarks on why TriangleFan can't be used here.
            std::vector<ShapeVertex> rxVerts = BarStripAroundReadout(loFraction, hiFraction, rr, rg, rb, ra, spotsBottom);
            PrepareShape(_rxPassbandShape, rxVerts, _pipelineTriangleStrip, updates, drawList);
        }
    }

    double fraction = (_tunedHz - _rulerMinHz) / (_rulerMaxHz - _rulerMinHz);
    float xPos = -1.0f + 2.0f * static_cast<float>(fraction);
    // Top stops below the frequency readout when it sits over the line.
    const int tuneTopPx = TuneLineTopPx(this, static_cast<int>(fraction * width()), spotsBottom);
    const float tuneTopY = std::max(-1.0f, 1.0f - 2.0f * static_cast<float>(tuneTopPx) / static_cast<float>(TraceAreaHeight()));
    std::vector<ShapeVertex> tuneVerts = {
        {xPos, -1.0f, 1.0f, 1.0f, 0.0f, 0.8f},
        {xPos, tuneTopY, 1.0f, 1.0f, 0.0f, 0.8f},
    };
    PrepareShape(_tuningLineShape, tuneVerts, _pipelineLineStrip, updates, drawList);

    if (_txFilterVisible && _rulerMaxHz > _rulerMinHz) {
        double spanHz = _rulerMaxHz - _rulerMinHz;
        double loHz = _tunedHz + _txFilterLowOffsetHz;
        double hiHz = _tunedHz + _txFilterHighOffsetHz;
        if (loHz < _rulerMaxHz && hiHz > _rulerMinHz) {
            double loFraction = std::clamp((loHz - _rulerMinHz) / spanHz, 0.0, 1.0);
            double hiFraction = std::clamp((hiHz - _rulerMinHz) / spanHz, 0.0, 1.0);

            int opacityPercent = 24;
            QVariant opacityVar = qApp->property("TxFilterOpacity");
            if (opacityVar.isValid()) opacityPercent = std::clamp(opacityVar.toInt(), 0, 100);
            const float txa = opacityPercent / 100.0f;
            const QColor txBarColor = GetTxFilterBarColor();
            const float txr = static_cast<float>(txBarColor.redF());
            const float txg = static_cast<float>(txBarColor.greenF());
            const float txb = static_cast<float>(txBarColor.blueF());
            // TriangleStrip order (BL, BR, TL, TR), not a fan - see the RX
            // passband shading's own identical remarks just above.
            std::vector<ShapeVertex> txVerts = BarStripAroundReadout(loFraction, hiFraction, txr, txg, txb, txa, spotsBottom);
            PrepareShape(_txPassbandShape, txVerts, _pipelineTriangleStrip, updates, drawList);
        }
    }
}

void QRhiSpectrumRenderer::paintEvent(QPaintEvent* event) {
    // GPU content first (QRhiWidget's own composition into this widget's
    // backing store), THEN a QPainter overlay pass for text - same
    // "QPainter-on-top-of-GPU-content" pattern OpenGLSpectrumRenderer used
    // for its own ruler-label/DX-spot-text overlay (see that class's own
    // paintGL remarks), ported to QRhiWidget's different composition model
    // (an offscreen-rendered texture composited by the base paintEvent,
    // not an interleaved GL/QPainter pass inside one GL context) - this is
    // exactly the thing Phase 2 of the project's own plan flagged as
    // needing live verification rather than assumed - confirmed working,
    // 2026-09-03 (ruler labels/DX-spot text correctly composite on top of
    // the GPU-rendered trace, live-verified on real hardware).
    QRhiWidget::paintEvent(event);

    const int widgetHeight = height();

    if (_waterfallRulerLabelsEnabled && _rulerMaxHz > _rulerMinHz && widgetHeight > 20) {
        QPainter painter(this);
        // Ruler text matches the QPainter spectrum / TX meter ruler (SpectrumWidget::PaintFrequencyRuler): bold 10px,
        // gold labels with small grey tick marks (user, 2026-09-21: the main RX ruler should match the TX meter one).
        QFont rulerFont = painter.font();
        rulerFont.setPixelSize(10);
        rulerFont.setBold(true);
        painter.setFont(rulerFont);

        // Solid black backing band, 2026-09-05 (user: "can we have a black
        // filled background so the ruler text can be read") - see
        // OpenGLSpectrumRenderer::paintGL's own identical 2026-09-05 fix
        // (opengl_spectrum_renderer.cpp) for the full remarks; ported here
        // to keep both GPU renderers' ruler readability in sync.
        const int rulerBandHeight = QFontMetrics(painter.font()).height() + 4;
        // Band-plan colour bar, 2026-09-28 - see
        // OpenGLSpectrumRenderer::paintGL's own identical addition
        // (opengl_spectrum_renderer.cpp) for the full remarks; ported here
        // to keep both GPU renderers in sync, same precedent as everything
        // else in this ruler block.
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

        // Moved to the TOP of the widget, 2026-09-04 - see
        // OpenGLSpectrumRenderer::paintGL's own identical 2026-09-04
        // remarks (opengl_spectrum_renderer.cpp) for the full reasoning;
        // same overlay-not-viewport-shrink choice, mirrored here to keep
        // both GPU renderers' ruler placement in sync.
        int labelY = rulerTop + 12;
        for (double hz = firstTick; hz <= _rulerMaxHz; hz += tickStep) {
            double fraction = (hz - _rulerMinHz) / visibleSpan;
            int xPixel = static_cast<int>(width() * fraction);

            // Plain decimal MHz, precision scaled to the tick step - matches
            // SpectrumWidget::FormatRulerLabel exactly (spectrum_widget.cpp)
            // and OpenGLSpectrumRenderer's own identical fix, 2026-09-06
            // (user: "why is the frequency ruler showing the frequencies as
            // 14.3m etc it should be in this format 14.235 etc"). The old
            // "%1M"/"%1k" format was hardcoded to 1 decimal regardless of
            // zoom level - at a tightly zoomed-in span, adjacent ticks a few
            // kHz apart could even round to the exact same displayed text.
            int decimals = tickStep >= 1000 ? 3 : tickStep >= 100 ? 4 : tickStep >= 10 ? 5 : 6;
            QString freqText = QString::number(hz / 1'000'000.0, 'f', decimals);

            QFontMetrics fm(painter.font());
            int textWidth = fm.horizontalAdvance(freqText);
            painter.setPen(QPen(QColor(0x90, 0x90, 0x90), 1));
            painter.drawLine(xPixel, rulerTop + rulerBandHeight - 7, xPixel, rulerTop + rulerBandHeight - 2);
            painter.setPen(rulerLabelColor);
            painter.drawText(xPixel - textWidth / 2, labelY, freqText);
        }
    }

    _spotFollower.BeginFrame(QDateTime::currentMSecsSinceEpoch());
    ForgetPaintedSpots();
    if (!_dxSpots.empty() && _rulerMaxHz > _rulerMinHz) PaintSpotOverlay(_dxSpots, GetSpotTextColor(), TraceAreaHeight());
    // Digital-mode (FT8/FT4/WSPR) decode markers, 2026-10-02 - see
    // SpectrumWidget::paintEvent's own identical extension
    // (spectrum_widget.cpp) for the full reasoning. Same bright green as
    // the globe widget's own digital-spot markers.
    if (!_digitalSpots.empty() && _rulerMaxHz > _rulerMinHz) {
        PaintSpotOverlay(_digitalSpots, QColor(77, 243, 101), TraceAreaHeight());
    }
}

void QRhiSpectrumRenderer::PaintSpotOverlay(const std::vector<SpectrumSpot>& spots, const QColor& color,
                                              int widgetHeight) {
    QPainter spotPainter(this);
    spotPainter.setPen(QPen(color, 1));
    QFont spotFont = GetSpotFont();
    spotPainter.setFont(spotFont);
    QFontMetrics fm(spotFont);
    // Cleared below the ruler + band-plan bar - see
    // OpenGLSpectrumRenderer's own identical 2026-09-28 remarks
    // (opengl_spectrum_renderer.cpp) for the full reasoning.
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
    for (const auto& p : placements) {
        int lineTopY = baseLabelY + p.tickStartRow * rowHeight + 2;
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
}

void QRhiSpectrumRenderer::SetPixels(const std::vector<float>& pixels) {
    if (_peakHoldEnabled) UpdatePeakHold(pixels);
    _pixels = pixels;
    update();
}

void QRhiSpectrumRenderer::SetPeakHoldEnabled(bool enabled) {
    _peakHoldEnabled = enabled;
    if (!enabled) {
        _peakHoldValues.clear();
        _peakHoldHangRemaining.clear();
        _peakHoldTimerValid = false;
    }
    update();
}

void QRhiSpectrumRenderer::UpdatePeakHold(const std::vector<float>& pixels) {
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

void QRhiSpectrumRenderer::SetFrequencyRange(double minHz, double maxHz, double tunedHz) {
    _rulerMinHz = minHz;
    _rulerMaxHz = maxHz;
    _tunedHz = tunedHz;
    update();
}

void QRhiSpectrumRenderer::SetTxFilterEdges(double lowOffsetHz, double highOffsetHz, bool visible) {
    _txFilterLowOffsetHz = lowOffsetHz;
    _txFilterHighOffsetHz = highOffsetHz;
    _txFilterVisible = visible;
    update();
}

void QRhiSpectrumRenderer::SetRxFilterEdges(double lowOffsetHz, double highOffsetHz, bool visible) {
    _rxFilterLowOffsetHz = lowOffsetHz;
    _rxFilterHighOffsetHz = highOffsetHz;
    _rxFilterVisible = visible;
    update();
}

int QRhiSpectrumRenderer::NoiseFloorLineYPixels() const {
    if (_maxDb <= _minDb) return TraceAreaHeight();
    float db = std::clamp(static_cast<float>(_noiseFloorDb), _minDb, _maxDb);
    float frac = (db - _minDb) / (_maxDb - _minDb);
    return static_cast<int>((1.0f - frac) * TraceAreaHeight());
}

void QRhiSpectrumRenderer::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {   // a right-click opens the options menu; it must not tune or drag (as the CPU spectrum)
        QRhiWidget::mousePressEvent(event);
        return;
    }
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

void QRhiSpectrumRenderer::mouseMoveEvent(QMouseEvent* event) {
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

void QRhiSpectrumRenderer::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QRhiWidget::mouseReleaseEvent(event);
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

std::optional<double> QRhiSpectrumRenderer::HitTestDxSpot(const QPoint& pos) const {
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

void QRhiSpectrumRenderer::wheelEvent(QWheelEvent* event) {
    int numSteps = static_cast<int>(event->angleDelta().y() / 120.0);
    if (numSteps == 0) return;
    emit FrequencyStepRequested(numSteps, _baseStepHz);
}

bool QRhiSpectrumRenderer::event(QEvent* event) {
    if (event->type() == QEvent::Gesture) {
        auto* gestureEvent = dynamic_cast<QGestureEvent*>(event);
        if (auto* pinch = gestureEvent->gesture(Qt::PinchGesture)) {
            HandlePinchGesture(dynamic_cast<QPinchGesture*>(pinch));
            return true;
        }
    }
    return QRhiWidget::event(event);
}

void QRhiSpectrumRenderer::HandlePinchGesture(QPinchGesture* gesture) {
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
