#include "qrhi_render_retry.hpp"
#include "qrhi_waterfall_3d_widget.hpp"
#include "custom_gradient.hpp"
#include "waterfall_3d_decor.hpp"

#include <functional>
#include <QTimer>
#include <QApplication>
#include <QFile>
#include <QVector3D>
#include <algorithm>
#include <cstring>

namespace hl2::gui {

namespace {
struct RgbColor { uint8_t r, g, b; };

// Byte-for-byte the same helper as Waterfall3DWidget's own file-local
// Waterfall3DGradientColor (waterfall_3d_widget.cpp) - see that function's
// own remarks for the full "custom library wins if selected, else a named
// built-in, offset convention flip" story. Duplicated rather than shared
// since the two renderer classes don't otherwise share an implementation
// base - matches this codebase's own established precedent (e.g.
// QRhiSpectrumRenderer/OpenGLSpectrumRenderer's own GetTraceColorFromSettings).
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
    if (preset.isEmpty()) preset = "Thermal";

    return [stops = Waterfall3DBuiltinGradientStops(preset), at, rgb](float t) { return rgb(LerpGradientStops(stops, at(t))); };
}

RgbColor Waterfall3DGradientColor(float t, bool isRx2) { return Waterfall3DGradient(isRx2)(t); }

QShader LoadBakedShader(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning() << "QRhiWaterfall3DWidget: failed to open baked shader" << path;
        return QShader();
    }
    return QShader::fromSerialized(f.readAll());
}

#pragma pack(push, 1)
struct TerrainUboData {
    float params[4];  // heightScale, horizonY, rowFraction, floor lift
    float params2[4]; // exposure, unused, opacity, style (Waterfall3DShaderMode)
    float holo[4];    // streak foot colour, haze
    float holoGrid[4]; // side wall colour, view width in pixels
};
#pragma pack(pop)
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

void QRhiWaterfall3DWidget::SetDbRange(float minDb, float maxDb) {
    if (minDb == _minDb && maxDb == _maxDb) return;
    _minDb = minDb;
    _maxDb = maxDb;
    if (_history.Empty()) return;
    _recolorPending = true;
    update();
}

QRhiWaterfall3DWidget::QRhiWaterfall3DWidget(QWidget* parent, GpuRendererBackend backend) : QRhiWidget(parent) {
    setAttribute(Qt::WA_OpaquePaintEvent);   // it draws every pixel, so the panels behind need not be repainted on each frame
    setMinimumHeight(150);
    // See gpu_renderer_backend.hpp's own remarks - MainWindow only passes
    // Direct3D11 once it has also skipped constructing the raw-OpenGL
    // Waterfall3DWidget for the whole window (Phase 5).
    setApi(backend == GpuRendererBackend::Direct3D11 ? QRhiWidget::Api::Direct3D11 : QRhiWidget::Api::OpenGL);
    InstallRenderFailedRetry(this, "QRhiWaterfall3DWidget");
    setSampleCount(4); // matches the OpenGL version's own 4x MSAA QSurfaceFormat

    auto meshDims = ResolveMeshDimensions(_quality);
    _meshRows = meshDims.rows;
}

QRhiWaterfall3DWidget::~QRhiWaterfall3DWidget() = default;

void QRhiWaterfall3DWidget::CompileResources() {
    if (_hologramPipeline) return; // already built - initialize() can run more than once

    QRhi* r = rhi();

    _terrainUniformBuffer = r->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(TerrainUboData));
    _terrainUniformBuffer->create();

    _historyTexture = r->newTexture(QRhiTexture::RGBA8, QSize(kTextureCols, kTextureRows), 1, QRhiTexture::UsedAsTransferSource);
    _historyTexture->create();
    // render() scrolls by way of this one: copying a texture onto an overlapping part of itself has no defined result.
    _spareTexture = r->newTexture(QRhiTexture::RGBA8, QSize(kTextureCols, kTextureRows), 1, QRhiTexture::UsedAsTransferSource);
    _spareTexture->create();
    _historySampler = r->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                     QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
    _historySampler->create();

    // Start fully at the floor color, not undefined GPU memory - same
    // "deterministic quiet-band look before any row is ever pushed"
    // reasoning as the OpenGL version's own initializeGL.
    {
        RgbColor floor = Waterfall3DGradientColor(0.0f, _isRx2);
        QByteArray blank(static_cast<int>(kTextureCols) * kTextureRows * 4, char(0));
        for (int i = 0; i < blank.size(); i += 4) {
            blank[i] = static_cast<char>(floor.r);
            blank[i + 1] = static_cast<char>(floor.g);
            blank[i + 2] = static_cast<char>(floor.b);
            blank[i + 3] = char(0);
        }
        QRhiResourceUpdateBatch* initUpdates = r->nextResourceUpdateBatch();
        QRhiTextureSubresourceUploadDescription sub(blank);
        initUpdates->uploadTexture(_historyTexture, QRhiTextureUploadDescription({QRhiTextureUploadEntry(0, 0, sub)}));
        // Applied immediately, well before the first real render() needs
        // this texture bound - resourceUpdate() doesn't need an active pass.
        // A QRhiCommandBuffer isn't available here (CompileResources has no
        // cb parameter), so this rides along with the constructor-time
        // buffer creation instead - queued and merged into the very first
        // render() call's own update batch via the _meshDirty path, same
        // timing QRhiSpectrumRenderer's clip-correction buffer uses.
        _pendingInitTextureUpdates = initUpdates;
    }
    // New textures after a move to another window: the next render() puts the history back.
    if (!_history.Empty()) _recolorPending = true;

    _terrainSrb = r->newShaderResourceBindings();
    _terrainSrb->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, _terrainUniformBuffer),
        QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::VertexStage, _historyTexture, _historySampler),
    });
    _terrainSrb->create();

    const QShader terrainVs = LoadBakedShader(QStringLiteral(":/shaders/shaders/waterfall3d_terrain.vert.qsb"));
    const QShader terrainFs = LoadBakedShader(QStringLiteral(":/shaders/shaders/waterfall3d_terrain.frag.qsb"));

    QRhiVertexInputLayout terrainLayout;
    terrainLayout.setBindings({QRhiVertexInputBinding(sizeof(HologramVertex))});
    terrainLayout.setAttributes({
        QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float2, 0),
    });

    // See-through lines that add their light together, so no depth test. The widget's own alpha stays solid.
    _hologramPipeline = r->newGraphicsPipeline();
    _hologramPipeline->setTopology(QRhiGraphicsPipeline::Lines);
    _hologramPipeline->setCullMode(QRhiGraphicsPipeline::None);
    _hologramPipeline->setDepthTest(false);
    _hologramPipeline->setDepthWrite(false);
    QRhiGraphicsPipeline::TargetBlend glow;
    glow.enable = true;
    glow.srcColor = QRhiGraphicsPipeline::SrcAlpha;
    glow.dstColor = QRhiGraphicsPipeline::One;
    glow.srcAlpha = QRhiGraphicsPipeline::Zero;
    glow.dstAlpha = QRhiGraphicsPipeline::One;
    _hologramPipeline->setTargetBlends({glow});
    _hologramPipeline->setSampleCount(sampleCount());
    _hologramPipeline->setShaderStages({{QRhiShaderStage::Vertex, terrainVs}, {QRhiShaderStage::Fragment, terrainFs}});
    _hologramPipeline->setVertexInputLayout(terrainLayout);
    _hologramPipeline->setShaderResourceBindings(_terrainSrb);
    _hologramPipeline->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
    _hologramPipeline->create();

}

void QRhiWaterfall3DWidget::initialize(QRhiCommandBuffer* cb) {
    Q_UNUSED(cb);
    CompileResources();
}

void QRhiWaterfall3DWidget::releaseResources() {
    delete _hologramPipeline; _hologramPipeline = nullptr;
    delete _hologramVertexBuffer; _hologramVertexBuffer = nullptr;
    delete _terrainSrb; _terrainSrb = nullptr;
    delete _terrainUniformBuffer; _terrainUniformBuffer = nullptr;
    delete _historyTexture; _historyTexture = nullptr;
    delete _spareTexture; _spareTexture = nullptr;
    delete _historySampler; _historySampler = nullptr;
    _meshDirty = true;
}

void QRhiWaterfall3DWidget::BuildMeshGeometry(QRhiResourceUpdateBatch* updates) {
    QRhi* r = rhi();

    _hologramBuiltWidth = renderTarget() ? renderTarget()->pixelSize().width() : 0;
    const std::vector<HologramVertex> hologram = Waterfall3DVertices(_meshStyle, HologramColumns(_quality), _meshRows, _hologramBuiltWidth);
    delete _hologramVertexBuffer;
    _hologramVertexBuffer = r->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer,
                                          static_cast<quint32>(hologram.size() * sizeof(HologramVertex)));
    _hologramVertexBuffer->create();
    updates->uploadStaticBuffer(_hologramVertexBuffer, hologram.data());
    _hologramVertexCount = static_cast<int>(hologram.size());
    _builtStyle = _meshStyle;
}

void QRhiWaterfall3DWidget::SetQuality(Waterfall3DQuality quality) {
    _quality = quality;
    auto dims = ResolveMeshDimensions(quality);
    _meshRows = dims.rows;
    // Deliberately does NOT touch rhi()/buffers here - see BuildMeshGeometry's
    // own remarks. The actual rebuild happens at the start of the next
    // render() call.
    _meshDirty = true;
    update();
}

void QRhiWaterfall3DWidget::SetHistoryDepthRows(int rows) {
    _historyDepthRows = std::clamp(rows, kMinHistoryRows, kTextureRows);
    update();
}

void QRhiWaterfall3DWidget::PushRow(const std::vector<float>& row) {
    if (row.empty()) return;

    std::vector<float> columnDb = ResampleRowPeak(row, kTextureCols); // strongest value per column, so narrow signals survive the 3840 -> 512 fit
    if (_smoothingEnabled) columnDb = SmoothRowValues(columnDb, 1);
    _history.Push(columnDb);
    if (!isVisible()) {   // the 2D waterfall is showing: colour it all from the history when this is next drawn
        _pendingRows.clear();
        _recolorPending = true;
        return;
    }

    std::vector<uint8_t> rowPixels(static_cast<size_t>(kTextureCols) * 4);
    const auto gradient = Waterfall3DGradient(_isRx2);
    for (int col = 0; col < kTextureCols; col++) {
        float t = _maxDb > _minDb ? (columnDb[static_cast<size_t>(col)] - _minDb) / (_maxDb - _minDb) : 0.0f;
        t = std::isfinite(t) ? std::clamp(t, 0.0f, 1.0f) : 0.0f;   // zero range or NaN: floor colour, never a NaN into the colour cast
        RgbColor c = gradient(t);
        rowPixels[static_cast<size_t>(col) * 4 + 0] = c.r;
        rowPixels[static_cast<size_t>(col) * 4 + 1] = c.g;
        rowPixels[static_cast<size_t>(col) * 4 + 2] = c.b;
        rowPixels[static_cast<size_t>(col) * 4 + 3] = static_cast<uint8_t>(HologramLevel(columnDb[static_cast<size_t>(col)], _minDb, _maxDb) * 255.0f + 0.5f); // see Waterfall3DHistory::Pixels
    }
    // Queued, not applied here - see this class's own header remarks
    // (_pendingRows) for why: rhi() is only safe to call from
    // initialize()/render(), and PushRow is called from the app's
    // real-time meter tick, not from within a render callback.
    _pendingRows.push_back(std::move(rowPixels));
    // While hidden nothing is drawn and the rows wait: older ones than the texture can hold would only use memory.
    if (_pendingRows.size() > static_cast<size_t>(kTextureRows)) _pendingRows.erase(_pendingRows.begin());
    update();
}

void QRhiWaterfall3DWidget::render(QRhiCommandBuffer* cb) {
    QRhiRenderTarget* rt = renderTarget();
    if (!rt) return;

    QRhiResourceUpdateBatch* updates = rhi()->nextResourceUpdateBatch();
    if (_pendingInitTextureUpdates) {
        updates->merge(_pendingInitTextureUpdates);
        _pendingInitTextureUpdates = nullptr;
    }

    if (rt->pixelSize().width() != _hologramBuiltWidth) _meshDirty = true;   // the holographic streaks are spaced in screen pixels
    if (_meshStyle != _builtStyle) _meshDirty = true;   // stacked lines are a different line list
    if (_meshDirty) {
        BuildMeshGeometry(updates);
        _meshDirty = false;
    }

    // Drain rows PushRow queued since the last frame, in order - see
    // PushRow's own remarks.
    if (_recolorPending && _historyTexture) {
        _recolorPending = false;
        _pendingRows.clear();   // they are in the history already
        const std::vector<std::uint8_t> pixels = _history.Pixels(_minDb, _maxDb, Waterfall3DPalette(_isRx2));
        QRhiTextureSubresourceUploadDescription whole(pixels.data(), static_cast<quint32>(pixels.size()));
        updates->uploadTexture(_historyTexture, QRhiTextureUploadDescription({QRhiTextureUploadEntry(0, 0, whole)}));
    }
    for (const auto& rowPixels : _pendingRows) {
        QRhiTextureCopyDescription copyDesc;
        copyDesc.setPixelSize(QSize(kTextureCols, kTextureRows - 1));
        updates->copyTexture(_spareTexture, _historyTexture, copyDesc);
        copyDesc.setDestinationTopLeft(QPoint(0, 1));
        updates->copyTexture(_historyTexture, _spareTexture, copyDesc);

        QRhiTextureSubresourceUploadDescription sub(rowPixels.data(), static_cast<quint32>(rowPixels.size()));
        sub.setSourceSize(QSize(kTextureCols, 1));
        sub.setDestinationTopLeft(QPoint(0, 0));
        updates->uploadTexture(_historyTexture, QRhiTextureUploadDescription({QRhiTextureUploadEntry(0, 0, sub)}));
    }
    _pendingRows.clear();

    // Every upload for this frame goes into this one batch, applied by beginPass(): QRhi forbids a resource update once a pass
    // has started recording (Direct3D11 would crash on it).
    if (_hologramPipeline) {
        const float aspect = height() > 0 ? static_cast<float>(width()) / height() : 1.0f;
        TerrainUboData uboData{};
        uboData.params[0] = _heightScale;
        uboData.params[1] = HologramHorizonY(_camera, aspect);
        uboData.params[2] = static_cast<float>(_historyDepthRows) / kTextureRows; // rowFraction
        uboData.params[3] = _floorLift;
        uboData.params2[0] = _meshStyle == Waterfall3DMeshStyle::Dots   // dots hardly overlap: no automatic dimming
            ? 1.0f : HologramExposure(_history.MeanSignalPart(_minDb, _maxDb, _floorLift), _heightScale);
        uboData.params2[1] = HologramRowStep(_historyDepthRows, _meshRows);
        uboData.params2[2] = _opacity;
        uboData.params2[3] = static_cast<float>(Waterfall3DShaderMode(_meshStyle));
        const RgbColor foot = Waterfall3DGradientColor(kHologramFootLevel, _isRx2);
        uboData.holo[0] = foot.r / 255.0f;
        uboData.holo[1] = foot.g / 255.0f;
        uboData.holo[2] = foot.b / 255.0f;
        uboData.holo[3] = _haze;
        uboData.holoGrid[0] = _gridColour.redF();
        uboData.holoGrid[1] = _gridColour.greenF();
        uboData.holoGrid[2] = _gridColour.blueF();
        uboData.holoGrid[3] = static_cast<float>(rt->pixelSize().width());
        updates->updateDynamicBuffer(_terrainUniformBuffer, 0, sizeof(uboData), &uboData);
    }

    cb->beginPass(rt, QColor(Qt::black), {1.0f, 0}, updates);   // black: the glow has to stand out

    const QSize pixelSize = rt->pixelSize();
    cb->setViewport(QRhiViewport(0, 0, static_cast<float>(pixelSize.width()), static_cast<float>(pixelSize.height())));
    RenderTerrain(cb);

    cb->endPass();
}

void QRhiWaterfall3DWidget::RenderTerrain(QRhiCommandBuffer* cb) {
    if (!_hologramPipeline || !_hologramVertexBuffer || _hologramVertexCount == 0) return;
    cb->setGraphicsPipeline(_hologramPipeline);
    cb->setShaderResources(_terrainSrb);
    const QRhiCommandBuffer::VertexInput lines(_hologramVertexBuffer, 0);
    cb->setVertexInput(0, 1, &lines);
    const int skip = _showWalls ? 0 : std::min(kHologramGridVertices, _hologramVertexCount);   // the walls come first in the list
    if (_hologramVertexCount > skip) cb->draw(static_cast<quint32>(_hologramVertexCount - skip), 1, static_cast<quint32>(skip), 0);
}

} // namespace hl2::gui
