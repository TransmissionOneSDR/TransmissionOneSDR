#include "spectrum_widget.hpp"
#include "scale_drag.hpp"
#include "spectrum_bg_image.hpp"
#include "video_background.hpp"
#include "spectrum_grid_style.hpp"
#include "gradient_utils.hpp"
#include "dithered_gradient.hpp"
#include "custom_gradient.hpp"
#include "radio_constants.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include <QDateTime>
#include <QApplication>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>
#include <QThreadPool>
#include <QActionGroup>
#include <QContextMenuEvent>
#include <QMenu>
#include <QSettings>
#include <QFont>
#include <QFontMetrics>
#include <QGestureEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPinchGesture>
#include <QPointer>
#include <QHelpEvent>
#include <QWheelEvent>
#include <QWindow>

namespace hl2::gui {

SpectrumWidget::SpectrumWidget(QWidget* parent) : QWidget(parent), SpotSource(static_cast<const QWidget*>(this)) {
    setMinimumHeight(60);
    // Multi-touch pinch-to-zoom, 2026-08-03 (user: "can i use multi
    // touch to say zoom in and things like that like i can on my
    // windows surface pro") - Qt's own gesture framework talks straight
    // to Windows' real touch stack, no per-device code needed. See
    // PinchZoomPanRequested's own remarks for why this widget only
    // emits deltas rather than owning zoom/pan state itself.
    grabGesture(Qt::PinchGesture);
}

namespace {
qint64 SteadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
const char kSavedOutlineKey[] = "txSpectrum/compareOutline";
}  // namespace

void SpectrumWidget::InitTxView() {
    QSettings settings;
    _txWidthStyle = std::clamp(settings.value("txSpectrum/widthStyle", 1).toInt(), 0, 2);
    _txOptions = TxViewOptions::Load(settings);
    _txSaved = TxTrace::Parse(settings.value(kSavedOutlineKey).toByteArray());
    _txLook = static_cast<TxLook>(std::clamp(settings.value("txSpectrum/look", 0).toInt(), 0, 3));
    setMouseTracking(true);   // the readout follows the pointer without a button down
    // Its own tooltip text, shown only over the top strip: over the trace the readout is in that place.
    setProperty("tooltipKey", "@TxSpectrum");
    setProperty("tooltipAboveY", TxReadingsHeight() + TxScaled(kTxTopStripHeight));
}

void SpectrumWidget::SetTxLook(TxLook look) {
    if (look == _txLook) return;
    _txLook = look;
    _draggingTxEdge = 0;
    unsetCursor();
    setProperty("tooltipAboveY", TxReadingsHeight() + TxScaled(kTxTopStripHeight));
    QSettings().setValue("txSpectrum/look", static_cast<int>(look));
    update();
}

void SpectrumWidget::SetTxReadings(const TxReadings& readings) {
    const auto same = [](double a, double b) { return std::lround(a * 10.0) == std::lround(b * 10.0); };
    if (same(readings.micDb, _txReadings.micDb) && same(readings.alcDb, _txReadings.alcDb) && same(readings.swr, _txReadings.swr)
        && readings.pureSignal == _txReadings.pureSignal)
        return;
    _txReadings = readings;
    if (_txLook == TxLook::Instrument || _txLook == TxLook::Analyser) update();
}

double SpectrumWidget::TxScale() const { return std::clamp(std::min(width() / 520.0, height() / 220.0), 0.5, 4.0); }

int SpectrumWidget::TxScaled(int px) const { return static_cast<int>(std::lround(px * TxScale())); }

int SpectrumWidget::TxReadingsHeight() const { return _isTx && _txLook == TxLook::Instrument ? TxScaled(22) : 0; }

int SpectrumWidget::TxWaterfallHeight() const {
    if (!_isTx || (_txLook != TxLook::Instrument && _txLook != TxLook::Waterfall)) return 0;
    const int room = height() - TxReadingsHeight() - TxScaled(kTxTopStripHeight) - TxScaled(kTxBottomRowHeight);
    return room < TxScaled(90) ? 0 : room * 2 / 5;
}

int SpectrumWidget::TxStripStyle() const { return _txLook == TxLook::Analyser || _txLook == TxLook::Clean ? 0 : _txWidthStyle; }

int SpectrumWidget::TxPassbandSide() const {
    return _txFilterVisible ? TxSideOf(_txFilterLowOffsetHz, _txFilterHighOffsetHz) : 0;
}

void SpectrumWidget::SetTxState(bool transmitting, bool tuning) {
    const TxState state = !transmitting ? TxState::Idle : tuning ? TxState::Tune : TxState::OnAir;
    _txOutline.SetKeyed(state == TxState::OnAir, SteadyMs());
    if (state == _txState) return;
    _txState = state;
    update();
}

void SpectrumWidget::SetTxViewOptions(const TxViewOptions& options) {
    _txOptions = options;
    if (!options.keepOutline) _txOutline.Clear();
    QSettings settings;
    options.Save(settings);
    update();
}

void SpectrumWidget::InsertTxMenu(QMenu& menu, QAction* before) {
    if (!_isTx) return;
    TxMenuState state;
    state.options = _txOptions;
    state.widthStyle = _txWidthStyle;
    state.look = static_cast<int>(_txLook);
    state.haveOutline = !_txOutline.Trace().Empty();
    state.haveSaved = !_txSaved.Empty();
    state.zoomed = _txUserZoomed;
    // The menu may belong to a HUD that outlives this spectrum's stay on it.
    QPointer<SpectrumWidget> self(this);
    TxMenuHooks hooks;
    hooks.options = [self](const TxViewOptions& options) { if (self) self->SetTxViewOptions(options); };
    hooks.widthStyle = [self](int style) { if (self) self->SetTxWidthStyle(style); };
    hooks.look = [self](int look) { if (self) self->SetTxLook(static_cast<TxLook>(look)); };
    hooks.save = [self] {
        if (!self || self->_txOutline.Trace().Empty()) return;
        self->_txSaved = self->_txOutline.Trace();
        QSettings().setValue(kSavedOutlineKey, self->_txSaved.Serialize());
        self->update();
    };
    hooks.removeSaved = [self] {
        if (!self) return;
        self->_txSaved = {};
        QSettings().remove(kSavedOutlineKey);
        self->update();
    };
    hooks.clear = [self] {
        if (!self) return;
        self->_txOutline.Clear();
        self->update();
    };
    hooks.resetZoom = [self] {
        if (!self) return;
        self->_txUserZoomed = false;
        self->ApplyTxZoom();
        self->update();
    };
    InsertTxSpectrumChoices(menu, before, state, hooks);
}

void SpectrumWidget::PaintTxCompare(QPainter& painter, int traceHeight) {
    TxOverlay overlay;
    const double scale = TxScale();
    overlay.area = QSize(static_cast<int>(width() / scale), static_cast<int>(traceHeight / scale));
    overlay.viewLoOffsetHz = _rulerMinHz - _tunedHz;
    overlay.viewHiOffsetHz = _rulerMaxHz - _tunedHz;
    overlay.minDb = _minDb;
    overlay.maxDb = _maxDb;
    overlay.side = TxPassbandSide();
    overlay.state = _txState;
    overlay.outline = &_txOutline.Trace();
    overlay.saved = &_txSaved;
    overlay.options = _txOptions;
    if (_txPointer && _draggingTxEdge == 0) {
        const QPoint at(_txPointer->x(), _txPointer->y() - RulerTopOffset());
        if (at.x() >= 0 && at.x() < width() && at.y() >= 0 && at.y() < traceHeight) {
            overlay.pointer = QPoint(static_cast<int>(at.x() / scale), static_cast<int>(at.y() / scale));
            if (!_pixels.empty()) {
                const float level = PixelDbForColumn(_pixels, at.x(), width());
                if (std::isfinite(level) && level > _minDb) overlay.liveDb = level;
            }
        }
    }
    painter.save();
    painter.scale(scale, scale);
    PaintTxOverlay(painter, overlay);
    painter.restore();
}

void SpectrumWidget::leaveEvent(QEvent* event) {
    if (_txPointer) {
        _txPointer.reset();
        update();
    }
    QWidget::leaveEvent(event);
}

void SpectrumWidget::SetPixels(const std::vector<float>& pixels) {
    if (_peakHoldEnabled) UpdatePeakHold(pixels);
    _pixels = pixels;
    if (_isTx && _txOptions.keepOutline && !pixels.empty() && _fullMaxHz > _fullMinHz)
        _txOutline.Add(pixels, _fullMinHz - _tunedHz, _fullMaxHz - _tunedHz, TxPassbandSide(), SteadyMs());
    // Kept in every look, so that changing to a waterfall look shows the over just made.
    if (_isTx && _txState != TxState::Idle) _txWaterfall.Push(pixels, _minDb + 8.0f, _maxDb - 15.0f);
    // Worker drawing: the frame's data layer is drawn on another core and its completion repaints the widget (so no update() here, one repaint
    // per frame instead of two). Everything else that changes calls update() itself.
    if (WorkerRenderActive()) SubmitWorkerFrame();
    else update();
}

// ---- Worker-thread drawing of the data layer (2026-11-06) -------------------------------------------------------------------------------
struct SpectrumWidget::WorkerState {
    QMutex mutex;
    QImage ready;                 // newest finished image
    int readyTopRow = 0;          // first device row of it that holds anything
    size_t readyKey = 0;          // StyleKey of the params it was drawn from
    bool readyValid = false;
    bool running = false;         // a job is in the pool
    bool hasPending = false;      // a newer frame arrived while it ran: drawn right after
    SpectrumDataLayerParams pending;
    SpectrumWidget* target = nullptr;   // the widget to repaint; set to null (under the mutex) when it is destroyed
};

namespace {
void RunWorkerJob(std::shared_ptr<SpectrumWidget::WorkerState> state, SpectrumDataLayerParams current);
}

SpectrumWidget::~SpectrumWidget() {
    if (_worker) {
        QMutexLocker lock(&_worker->mutex);
        _worker->target = nullptr;   // a running job finishes its image but never touches this widget again
    }
}

bool SpectrumWidget::WorkerRenderActive() const {
    static const bool disabledByEnvironment = qEnvironmentVariableIsSet("HL2_NO_WORKER_RENDER");
    static const bool enoughCores = QThread::idealThreadCount() >= 2;
    if (disabledByEnvironment || !enoughCores || _isTx || _hudMode || !isVisible() || width() <= 0) return false;
    // A minimised window (console performance mode) or one put away with it still counts as visible: draw nothing for it.
    const QWindow* handle = window()->windowHandle();
    if (window()->isMinimized() || (handle && !handle->isExposed())) return false;
    const QVariant setting = qApp->property("SpectrumWorkerRender");   // the Settings > Display box; unset = off (experimental)
    return setting.isValid() && setting.toBool();
}

bool SpectrumWidget::BuildDataLayerParams(SpectrumDataLayerParams& out, bool withData) const {
    if (_pixels.empty()) return false;
    const int w = width();
    const int traceHeight = TraceHeightPixels();
    if (w <= 0 || traceHeight <= 0) return false;
    out.widthPx = w;
    out.traceHeightPx = traceHeight;
    out.dpr = devicePixelRatioF();
    out.fill = !_hudMode;   // (the gradient filled under the trace is a custom fill: not on a HUD)
    out.lineWidth = 1.0;    // thinned 2026-09-04 (user: "why is the trace outline so thick") - was 1.5 regardless of _ultraQuality
    if (out.fill) {
        // Fill gradient: a library gradient wins over a built-in preset (custom gradient library, 2026-08-15; built-in presets feed the same
        // multi-stop path, 2026-09-04). Laid over the full height (offset 0 = top, 1 = floor), the same at every frequency (2026-10-20).
        const QString librarySpectrumId = BgProperty("SpectrumGradientSelectedId", "SpectrumGradientSelectedIdRx2", "SpectrumGradientSelectedIdTx").toString();
        const CustomGradient* libraryGradient = librarySpectrumId.isEmpty() ? nullptr : CustomGradientLibrary::Instance().FindById(librarySpectrumId);
        if (libraryGradient) {
            out.fillStops = libraryGradient->stops;
        } else {
            QString preset = BgProperty("SpectrumGradientPreset", "SpectrumGradientPresetRx2", "SpectrumGradientPresetTx").toString();
            if (preset.isEmpty()) preset = "Classic Green";
            out.fillStops = BuiltinSpectrumGradientStops(preset);
        }
        std::sort(out.fillStops.begin(), out.fillStops.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
    }
    out.traceColor = GetTraceColor();
    out.traceColor.setAlpha((GetTraceOpacity() * 255) / 100);   // percentage to alpha
    out.traceStops = SelectedTraceGradientStops(_isRx2, _isTx);
    out.traceGradient = !out.traceStops.empty();
    if (!withData) return true;

    // One point per pixel column, sampling _pixels (which may be a different length than the widget's current width) via nearest-index lookup -
    // simple stretch-to-fit, no interpolation. The trace is held below the frequency readout / signal meter rather than running up through them
    // (the painter is shifted down by the ruler when it is active, so the caps, in widget pixels, are shifted the same way).
    const std::vector<int> overlayCaps = OverlayTopCapsPx(this, w);
    const int capShift = RulerTopOffset();
    const auto capY = [&](int x) { return overlayCaps.empty() ? 0.0f : static_cast<float>(std::clamp(overlayCaps[static_cast<size_t>(x)] - capShift, 0, traceHeight)); };
    const float dbRange = std::max(1e-3f, _maxDb - _minDb);   // never zero or negative: it divides below
    out.lineYs.resize(static_cast<size_t>(w));
    for (int x = 0; x < w; x++) {
        float level = PixelDbForColumn(_pixels, x, w);
        if (!std::isfinite(level)) level = _minDb;   // a NaN or infinite level must not reach the line drawing
        const float db = std::clamp(level, _minDb, _maxDb);
        out.lineYs[static_cast<size_t>(x)] = std::max(capY(x), traceHeight - (db - _minDb) / dbRange * traceHeight);
    }
    out.peakYs.clear();
    if (_peakHoldEnabled && _peakHoldValues.size() == _pixels.size() && !_peakHoldValues.empty()) {
        out.peakYs.resize(static_cast<size_t>(w));
        for (int x = 0; x < w; x++) {
            float peakLevel = PixelDbForColumn(_peakHoldValues, x, w);
            if (!std::isfinite(peakLevel)) peakLevel = _minDb;
            const float db = std::clamp(peakLevel, _minDb, _maxDb);
            out.peakYs[static_cast<size_t>(x)] = std::max(capY(x), traceHeight - (db - _minDb) / dbRange * traceHeight);
        }
    }
    return true;
}

void SpectrumWidget::SubmitWorkerFrame() {
    SpectrumDataLayerParams params;
    if (!BuildDataLayerParams(params, true)) { update(); return; }
    if (!_worker) {
        _worker = std::make_shared<WorkerState>();
        _worker->target = this;
    }
    {
        QMutexLocker lock(&_worker->mutex);
        if (_worker->running) {   // one job at a time: keep only the newest frame waiting
            _worker->pending = std::move(params);
            _worker->hasPending = true;
            return;
        }
        _worker->running = true;
    }
    std::shared_ptr<WorkerState> state = _worker;
    QThreadPool::globalInstance()->start([state, params = std::move(params)]() mutable { RunWorkerJob(state, std::move(params)); });
}

bool SpectrumWidget::BlitWorkerLayer(QPainter& painter, size_t styleKey) {
    if (!_worker) return false;
    QImage image;
    int topRow = 0;
    {
        QMutexLocker lock(&_worker->mutex);
        if (!_worker->readyValid || _worker->readyKey != styleKey) return false;
        image = _worker->ready;   // shares the pixels; the worker never writes into an image that has been handed over
        topRow = _worker->readyTopRow;
    }
    if (image.isNull()) return false;
    const qreal dpr = image.devicePixelRatio();
    painter.drawImage(QPointF(0, -kDataLayerMargin + topRow / dpr), image, QRectF(0, topRow, image.width(), image.height() - topRow));
    return true;
}

namespace {
void RunWorkerJob(std::shared_ptr<SpectrumWidget::WorkerState> state, SpectrumDataLayerParams current) {
    SpectrumDataLayerScratch scratch;
    QImage image;
    for (;;) {
        int topRow = 0;
        RenderDataLayerImage(current, scratch, image, topRow);
        const size_t key = current.StyleKey();
        QMutexLocker lock(&state->mutex);
        state->ready.swap(image);   // `image` is now the previous finished one, reused for the next frame (it is copied first if the GUI still holds it)
        state->readyKey = key;
        state->readyTopRow = topRow;
        state->readyValid = !state->ready.isNull();
        if (state->target) QMetaObject::invokeMethod(state->target, "update", Qt::QueuedConnection);
        if (!state->hasPending) {
            state->running = false;
            return;
        }
        current = std::move(state->pending);
        state->hasPending = false;
    }
}
} // namespace

void SpectrumWidget::SetPeakHoldEnabled(bool enabled) {
    _peakHoldEnabled = enabled;
    if (!enabled) {
        _peakHoldValues.clear();
        _peakHoldHangRemaining.clear();
        _peakHoldTimerValid = false;
    }
    update();
}

void SpectrumWidget::UpdatePeakHold(const std::vector<float>& pixels) {
    auto now = std::chrono::steady_clock::now();
    // Size mismatch (first call, or the analyzer's own pixel count
    // changed) - reset flat rather than try to remap indices, matching
    // this class's own established "just draw whatever's given" posture
    // toward a varying _pixels size (see SetPixels' own header remarks).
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

void SpectrumWidget::SetFrequencyRange(double minHz, double maxHz, double tunedHz) {
    _fullMinHz = minHz;
    _fullMaxHz = maxHz;
    _tunedHz = tunedHz;
    ApplyTxZoom();
    update();
}

void SpectrumWidget::SetTxWidthMarkers(std::vector<TxWidthMarker> markers, int currentIndex) {
    bool same = currentIndex == _txWidthCurrent && markers.size() == _txWidthMarkers.size();
    for (size_t i = 0; same && i < markers.size(); ++i) {
        same = markers[i].edgeOffsetHz == _txWidthMarkers[i].edgeOffsetHz && markers[i].label == _txWidthMarkers[i].label;
    }
    if (same) return;
    _txWidthMarkers = std::move(markers);
    _txWidthCurrent = currentIndex;
    ApplyTxZoom();
    update();
}

void SpectrumWidget::SetTxWidthStyle(int style) {
    style = std::clamp(style, 0, 2);
    if (style == _txWidthStyle) return;
    _txWidthStyle = style;
    QSettings().setValue("txSpectrum/widthStyle", style);
    update();
}

QRect SpectrumWidget::TxPillRect(size_t index) const {
    // The pills sit in a row centred in the marker row of the top strip; one that would not fit is left out.
    QFont font = this->font();
    font.setPixelSize(13);
    font.setBold(true);
    const QFontMetrics fm(font);
    constexpr int kPad = 10, kGap = 6, kPillH = 22;
    int total = 0;
    for (const auto& m : _txWidthMarkers) total += fm.horizontalAdvance(m.label) + 2 * kPad + kGap;
    total -= kGap;
    const int stripWidth = static_cast<int>(width() / TxScale());
    int x = std::max(0, (stripWidth - total) / 2);
    for (size_t i = 0; i < _txWidthMarkers.size(); ++i) {
        const int pillW = fm.horizontalAdvance(_txWidthMarkers[i].label) + 2 * kPad;
        if (x + pillW > stripWidth) return QRect();
        if (i == index) return QRect(x, kTxTopStripHeight - kPillH - 3, pillW, kPillH);
        x += pillW + kGap;
    }
    return QRect();
}

void SpectrumWidget::contextMenuEvent(QContextMenuEvent* event) {
    if (!_isTx) {
        QWidget::contextMenuEvent(event);
        return;
    }
    if (_txMenuFromHost) {   // a HUD's menu carries these choices as well as its own
        event->ignore();
        return;
    }
    QMenu menu(this);
    InsertTxMenu(menu, nullptr);
    menu.exec(event->globalPos());
    event->accept();
}

int SpectrumWidget::TxWidthMarkerAt(const QPoint& pos) const {
    const double scale = TxScale();
    const int x0 = static_cast<int>(pos.x() / scale);
    const int y = static_cast<int>((pos.y() - TxReadingsHeight()) / scale);   // within the width strip, unscaled
    if (!_isTx || _rulerMaxHz <= _rulerMinHz || width() < 2 || pos.y() < TxReadingsHeight() || y >= kTxTopStripHeight) return -1;
    if (TxStripStyle() == 0) {
        for (size_t i = 0; i < _txWidthMarkers.size(); ++i) {
            if (TxPillRect(i).contains(x0, y)) return static_cast<int>(i);
        }
        return -1;
    }
    constexpr int kHitX = 8;
    int best = -1;
    int bestDist = kHitX + 1;
    for (size_t i = 0; i < _txWidthMarkers.size(); ++i) {
        const double hz = _tunedHz + _txWidthMarkers[i].edgeOffsetHz;
        if (hz < _rulerMinHz || hz > _rulerMaxHz) continue;
        const int x = static_cast<int>((hz - _rulerMinHz) / (_rulerMaxHz - _rulerMinHz) * width());
        const int dist = std::abs(pos.x() - x);
        if (dist < bestDist) {
            bestDist = dist;
            best = static_cast<int>(i);
        }
    }
    return best;
}

void SpectrumWidget::ApplyTxZoom() {
    const double span = _fullMaxHz - _fullMinHz;
    if (!_isTx || span <= 0.0) {
        _rulerMinHz = _fullMinHz;
        _rulerMaxHz = _fullMaxHz;
        return;
    }
    // The view is centred on the carrier: the base range reaches as far either side of it as the data does on its wider side
    // (the part with no data is drawn at the floor), and the wheel zoom narrows it around the pointer.
    const double half = std::max(_tunedHz - _fullMinHz, _fullMaxHz - _tunedHz);
    if (half <= 0.0) {
        _rulerMinHz = _fullMinHz;
        _rulerMaxHz = _fullMaxHz;
        return;
    }
    const double baseMin = _tunedHz - half;
    // Fitted view: the carrier, the passband and every selectable width, with a little room either side. Left alone during an edge drag,
    // so that the axis does not move under the mouse.
    if (!_txUserZoomed && _draggingTxEdge == 0) {
        double lo = 0.0, hi = 0.0;
        if (_txFilterVisible) {
            lo = std::min({lo, _txFilterLowOffsetHz, _txFilterHighOffsetHz});
            hi = std::max({hi, _txFilterLowOffsetHz, _txFilterHighOffsetHz});
        }
        for (const auto& m : _txWidthMarkers) {
            lo = std::min(lo, m.edgeOffsetHz);
            hi = std::max(hi, m.edgeOffsetHz);
        }
        _viewLoFrac = 0.0;
        _viewHiFrac = 1.0;
        if (hi > lo) {
            const double pad = (hi - lo) * 0.15;
            _viewLoFrac = std::clamp((lo - pad + half) / (2.0 * half), 0.0, 1.0);
            _viewHiFrac = std::clamp((hi + pad + half) / (2.0 * half), 0.0, 1.0);
        }
    }
    _rulerMinHz = baseMin + _viewLoFrac * 2.0 * half;
    _rulerMaxHz = baseMin + _viewHiFrac * 2.0 * half;
}

float SpectrumWidget::PixelDbForColumn(const std::vector<float>& values, int x, int w) const {
    if (values.size() < 2) return values.empty() ? _minDb : values[0];
    const double columnFrac = static_cast<double>(x) / std::max(1, w - 1);
    double frac = _viewLoFrac + columnFrac * (_viewHiFrac - _viewLoFrac);
    if (_isTx && _fullMaxHz > _fullMinHz) {
        // View fraction -> frequency -> fraction of the data's own range.
        const double half = std::max(_tunedHz - _fullMinHz, _fullMaxHz - _tunedHz);
        const double hz = _tunedHz - half + frac * 2.0 * half;
        frac = (hz - _fullMinHz) / (_fullMaxHz - _fullMinHz);
        if (frac < 0.0 || frac > 1.0) return _minDb;
    }
    return values[static_cast<size_t>(std::clamp(frac, 0.0, 1.0) * static_cast<double>(values.size() - 1))];
}

void SpectrumWidget::SetTxFilterEdges(double lowOffsetHz, double highOffsetHz, bool visible) {
    _txFilterLowOffsetHz = lowOffsetHz;
    _txFilterHighOffsetHz = highOffsetHz;
    _txFilterVisible = visible;
    ApplyTxZoom();
    update();
}

void SpectrumWidget::SetTxFilterEdgeDrag(bool lowEdge, bool highEdge) {
    if (lowEdge == _txEdgeDragLow && highEdge == _txEdgeDragHigh) return; // called every meter tick: nothing to do unless it changed
    _txEdgeDragLow = lowEdge;
    _txEdgeDragHigh = highEdge;
    if (lowEdge || highEdge) setMouseTracking(true); // hover feedback (resize cursor) needs move events without a button down
    if (!lowEdge && !highEdge) {
        _draggingTxEdge = 0;
        unsetCursor();
    }
}

int SpectrumWidget::TxEdgeAt(int x) const {
    if (_isTx && _txLook == TxLook::Analyser) return 0;   // the analyser has no frequency axis to drag along
    if (!_txFilterVisible || (!_txEdgeDragLow && !_txEdgeDragHigh) || _rulerMaxHz <= _rulerMinHz || width() <= 0) return 0;
    constexpr int kEdgeGrabPx = 7;
    const double span = _rulerMaxHz - _rulerMinHz;
    const auto pixelOf = [&](double offsetHz) { return (_tunedHz + offsetHz - _rulerMinHz) / span * width(); };
    const double lowX = pixelOf(_txFilterLowOffsetHz);
    const double highX = pixelOf(_txFilterHighOffsetHz);
    const double dLow = _txEdgeDragLow ? std::abs(x - lowX) : 1e9;
    const double dHigh = _txEdgeDragHigh ? std::abs(x - highX) : 1e9;
    if (std::min(dLow, dHigh) > kEdgeGrabPx) return 0;
    return dHigh <= dLow ? 1 : -1;
}

void SpectrumWidget::SetRxFilterEdges(double lowOffsetHz, double highOffsetHz, bool visible) {
    _rxFilterLowOffsetHz = lowOffsetHz;
    _rxFilterHighOffsetHz = highOffsetHz;
    _rxFilterVisible = visible;
    update();
}


void SpectrumWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    ForgetPaintedSpots();

    // HiDPI-aware rendering, 2026-08-15 (user: "HiDPI2K display mode with
    // the ultra quality rendering option") - render at native device
    // resolution so lines stay crisp on 2K/4K displays. Line widths scale
    // inversely to device pixel ratio so they render at constant visual size.
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    if (_ultraQuality) {
        // High-quality rendering mode: smoother anti-aliasing and pixmap
        // filtering for 2K/4K displays. RTX 3060 can easily handle this.
        painter.setRenderHint(QPainter::Antialiasing, true);
    }

    // Custom background with support for gradients and images, 2026-08-15
    // (user: "add a custom colour gradient option for the spectrum
    // background / custom image").
    PaintBackground(painter);

    bool rulerActive = _rulerMaxHz > _rulerMinHz;
    const int traceHeight = TraceHeightPixels();

    // The frequency ruler sits below the trace, between the spectrum and the waterfall (user, 2026-11-27; at the top from
    // 2026-09-04 until then). It is painted last. Only the TX spectrum has a strip of its own above its trace.
    if (rulerActive && _isTx) {
        const double scale = TxScale();
        const int readings = TxReadingsHeight();
        painter.save();
        painter.scale(scale, scale);
        if (readings > 0) {
            PaintTxReadings(painter, QRect(0, 0, static_cast<int>(width() / scale), 22),
                            TxReadingsText(_txReadings, std::abs(_txFilterHighOffsetHz - _txFilterLowOffsetHz), _txState != TxState::Idle));
        }
        painter.translate(0, readings / scale);
        PaintTxTopStrip(painter);
        painter.restore();
        painter.translate(0, readings + TxScaled(kTxTopStripHeight));
    }

    if (rulerActive && _isTx && _txLook == TxLook::Analyser) {
        // Its own frequency axis (the passband only), so none of the spectrum layers below apply.
        painter.save();
        const double scale = TxScale();
        painter.scale(scale, scale);
        const int w = static_cast<int>(width() / scale);
        const int areaHeight = static_cast<int>((traceHeight + TxScaled(kTxBottomRowHeight)) / scale);
        const int metersWidth = w < 300 ? 0 : std::clamp(w / 4, 96, 150);
        PaintTxBars(painter, QRect(6, 18, w - metersWidth - 12, areaHeight - 20), _txState != TxState::Idle ? _pixels : std::vector<float>{},
                    _fullMinHz - _tunedHz, _fullMaxHz - _tunedHz, _txFilterLowOffsetHz, _txFilterHighOffsetHz, _txOutline.Trace(), _minDb, _maxDb);
        if (metersWidth > 0)
            PaintTxSideMeters(painter, QRect(w - metersWidth, 2, metersWidth - 4, areaHeight - 6), _txReadings, _txState != TxState::Idle);
        if (_txOptions.showKey && _txState != TxState::Idle) {
            QFont font = painter.font();
            font.setPixelSize(13);
            font.setBold(true);
            painter.setFont(font);
            painter.setPen(QColor(255, 90, 90));
            painter.drawText(QRect(6, 0, 120, 16), Qt::AlignLeft | Qt::AlignVCenter, _txState == TxState::Tune ? "TUNE" : "ON AIR");
        }
        painter.restore();
        return;
    }

    // Background grid, drawn before the trace so it sits behind it. On/off
    // control, 2026-08-15 (user: "the grid showing in the spectrum have
    // option to turn that on or off") - live qApp property, same pattern as
    // every other GUI Settings toggle in this app; defaults to shown (true)
    // when unset so existing installs don't lose the grid silently.
    // Display Grid, 2026-08-21 - a per-instance override (see
    // SetGridEnabledOverride's own remarks) takes precedence when set;
    // otherwise falls back to the existing app-wide toggle, unchanged.
    bool gridEnabled;
    if (_gridEnabledOverride.has_value()) {
        gridEnabled = *_gridEnabledOverride;
    } else {
        QVariant gridEnabledVar = qApp->property("SpectrumGridEnabled");
        gridEnabled = gridEnabledVar.isValid() ? gridEnabledVar.toBool() : true;
    }
    const int spotsBottom = SpotLabelsBottomPx();   // laid out once for everything below
    if (gridEnabled) {
        // The grid starts below any button rows lying on the spectrum and the spot labels (the painter is shifted down by the ruler).
        const int rowsBottom = std::max(RowsBottomPx(this), spotsBottom);
        painter.save();
        if (rowsBottom > 0) painter.setClipRect(0, std::max(0, rowsBottom - RulerTopOffset()), width(), traceHeight);
        PaintDbGrid(painter, traceHeight);
        if (rulerActive) PaintFrequencyGridLines(painter, traceHeight);
        painter.restore();
    }
    // Show Noise Floor, 2026-08-21 - independent of the grid on/off toggle
    // above (a reference line, not part of the grid itself), see
    // SetNoiseFloorEnabled's own remarks.
    if (_noiseFloorEnabled) PaintNoiseFloorLine(painter, traceHeight);

    // TX spectrum: every selectable width as a nested band behind the trace, widest first. The current width is the bright
    // edge (its shading is the normal TX filter shading below), the others are faint with dashed edges. A HUD gets edge lines
    // only, no fills.
    if (rulerActive && _isTx && TxStripStyle() == 1 && !_txWidthMarkers.empty()) {
        const double span = _rulerMaxHz - _rulerMinHz;
        const QColor bandColor = GetTxFilterBarColor();
        for (int i = static_cast<int>(_txWidthMarkers.size()) - 1; i >= 0; --i) {
            const auto& m = _txWidthMarkers[static_cast<size_t>(i)];
            const bool current = i == _txWidthCurrent;
            const double lo = std::min(m.nearOffsetHz, m.edgeOffsetHz);
            const double hi = std::max(m.nearOffsetHz, m.edgeOffsetHz);
            const int x0 = static_cast<int>(std::clamp((_tunedHz + lo - _rulerMinHz) / span, 0.0, 1.0) * width());
            const int x1 = static_cast<int>(std::clamp((_tunedHz + hi - _rulerMinHz) / span, 0.0, 1.0) * width());
            if (x1 <= x0) continue;
            if (!current && !_hudMode) {
                QColor fill = bandColor;
                fill.setAlpha(22);
                painter.fillRect(x0, 0, x1 - x0, traceHeight, fill);
            }
            QColor edge = bandColor.lighter(130);
            if (current) {
                painter.setPen(QPen(edge, 2));
            } else {
                edge.setAlpha(150);
                painter.setPen(QPen(edge, 1, Qt::DashLine));
            }
            const double farHz = _tunedHz + m.edgeOffsetHz;
            if (farHz >= _rulerMinHz && farHz <= _rulerMaxHz) {
                const int fx = static_cast<int>((farHz - _rulerMinHz) / span * width());
                painter.drawLine(fx, 0, fx, traceHeight);
            }
        }
    }

    if (!_pixels.empty() && !(_isTx && !_txOptions.showLive)) {
        // The data layer (gradient fill, trace line, peak hold) is drawn by PaintDataLayer (spectrum_data_layer.cpp). With worker drawing on, a
        // finished image made on another core is simply blitted here; when none matches (first frame, resized, restyled, switch off) it is
        // drawn on this thread, exactly as before, and a worker image is asked for.
        if (!WorkerRenderActive()) {
            // The normal case: build everything once and draw it here.
            SpectrumDataLayerParams params;
            if (BuildDataLayerParams(params, true)) PaintDataLayer(painter, params, _dataScratch);
        } else {
            SpectrumDataLayerParams styleParams;   // the look only (cheap): is the newest finished worker image still the right one?
            if (BuildDataLayerParams(styleParams, false) && !BlitWorkerLayer(painter, styleParams.StyleKey())) {
                SpectrumDataLayerParams params;
                if (BuildDataLayerParams(params, true)) PaintDataLayer(painter, params, _dataScratch);
                SubmitWorkerFrame();
            }
        }
    }

    // RX passband shading, 2026-08-16 - see SetRxFilterEdges's own
    // remarks. Painted BEFORE the TX preview below (RX is the "base
    // reality" of what's actually being heard, TX is an optional
    // hypothetical overlay on top of it) and well before the tuning line
    // (which stays visible over both). Always shown whenever the ruler is
    // active - unlike TX's own opt-in checkbox, this reflects the real,
    // always-on demodulated passband, matching a known-good reference implementation's own default
    // behavior.
    if (rulerActive && _rxFilterVisible && _tunedHz >= _rulerMinHz && _tunedHz <= _rulerMaxHz) {
        double loHz = _tunedHz + _rxFilterLowOffsetHz;
        double hiHz = _tunedHz + _rxFilterHighOffsetHz;
        int loX = static_cast<int>(std::clamp((loHz - _rulerMinHz) / (_rulerMaxHz - _rulerMinHz), 0.0, 1.0) * width());
        int hiX = static_cast<int>(std::clamp((hiHz - _rulerMinHz) / (_rulerMaxHz - _rulerMinHz), 0.0, 1.0) * width());
        // Real bug fix, 2026-09-04 (user: "check the opacity slider is
        // working for the bandwidth filter") - this was a hardcoded alpha
        // of 40, completely ignoring the "Bandwidth Bar Opacity" slider
        // (settings_window.cpp's own txFilterOpacitySlider/"TxFilterOpacity"
        // property) - which only ever affected the TX band just below,
        // even though the RX band is the one actually visible by default
        // (always-on) far more often. Same property, same slider, now
        // affects both bands together, matching the slider's own generic
        // "Bandwidth Bar Opacity" label rather than "TX" specifically.
        const int rxOpacityPercent = RxBandwidthBarOpacityPercent(_isRx2);
        QColor rxColor = GetRxFilterBarColor();
        rxColor.setAlpha((rxOpacityPercent * 255) / 100);
        // Nothing is shaded inside the frequency readout (painter is shifted down by the ruler).
        for (const auto& seg : SplitBarAroundReadout(this, loX, hiX, spotsBottom)) {
            const int top = std::clamp(seg.topPx - RulerTopOffset(), 0, traceHeight);
            painter.fillRect(seg.x0, top, seg.x1 - seg.x0, traceHeight - top, rxColor);
        }
    }

    // TX filter passband shading, 2026-08-08 - see SetTxFilterEdges's own
    // remarks. Painted BEFORE the tuning line below so the line stays
    // visible on top of the shaded band, matching a known-good reference implementation's own real
    // layering (filter shading is a background element, the tuning line
    // an overlay). Opacity control, 2026-08-15 (user: "settings/gui option
    // for the bandwidth yellow bar opacity") - reads the same live qApp
    // property OpenGLSpectrumRenderer::RenderTuningLine reads, so both
    // renderers stay in sync from one GUI Settings slider.
    if (rulerActive && _txFilterVisible && _tunedHz >= _rulerMinHz && _tunedHz <= _rulerMaxHz) {
        double loHz = _tunedHz + _txFilterLowOffsetHz;
        double hiHz = _tunedHz + _txFilterHighOffsetHz;
        int loX = static_cast<int>(std::clamp((loHz - _rulerMinHz) / (_rulerMaxHz - _rulerMinHz), 0.0, 1.0) * width());
        int hiX = static_cast<int>(std::clamp((hiHz - _rulerMinHz) / (_rulerMaxHz - _rulerMinHz), 0.0, 1.0) * width());
        int opacityPercent = 24; // Default matches this feature's original hardcoded 60/255 alpha
        QVariant opacityVar = qApp->property("TxFilterOpacity");
        if (opacityVar.isValid()) opacityPercent = std::clamp(opacityVar.toInt(), 0, 100);
        QColor txColor = GetTxFilterBarColor();
        txColor.setAlpha((opacityPercent * 255) / 100);
        for (const auto& seg : SplitBarAroundReadout(this, loX, hiX, spotsBottom)) {
            const int top = std::clamp(seg.topPx - RulerTopOffset(), 0, traceHeight);
            painter.fillRect(seg.x0, top, seg.x1 - seg.x0, traceHeight - top, txColor);
        }
    }

    // Tuning line, 2026-08-06 (user: "add a tuning line") - a vertical
    // marker at the tuned frequency, matching the standard SDR spectrum
    // convention (a known-good reference implementation draws its own equivalent). Only meaningful while
    // the ruler itself has a real range to place it within.
    if (rulerActive && !(_isTx && _txLook == TxLook::Clean) && _tunedHz >= _rulerMinHz && _tunedHz <= _rulerMaxHz) {
        int tuneX = static_cast<int>((_tunedHz - _rulerMinHz) / (_rulerMaxHz - _rulerMinHz) * width());
        painter.setPen(QPen(QColor(255, 255, 0), 1));
        // Starts below the frequency readout when it sits over the line (painter is shifted down by the ruler).
        painter.drawLine(tuneX, std::max(0, TuneLineTopPx(this, tuneX, spotsBottom) - RulerTopOffset()), tuneX, traceHeight);
    }

    // DX Cluster spot labels, 2026-08-27 (user: "option to have live spots
    // on the spectrum display above the signal traces... callsign/flag
    // shown"). Fixed top row, 2026-08-28 (user: "the spots on the
    // spectrum can you move those to the top of the spectrum display") -
    // was previously anchored to wherever the trace sat at that frequency
    // (a real signal-height-tracking marker, reusing the trace/peak-hold
    // overlay's own dB->Y formula); now a fixed band near the top, like a
    // conventional band-map spot row, so every label reads clearly in one
    // place regardless of signal strength - no longer needs _pixels/dB at
    // all for positioning.
    _spotFollower.BeginFrame(QDateTime::currentMSecsSinceEpoch());
    if (rulerActive && !_dxSpots.empty()) PaintSpotOverlay(painter, _dxSpots, GetSpotTextColor(), traceHeight);
    // Digital-mode (FT8/FT4/WSPR) decode markers, 2026-10-02 (user: "show
    // a small labeled tick at the actual tone frequency where an FT8/FT4/
    // WSPR decode happened, directly on the existing spectrum display") -
    // same overlay mechanism as DX spots (ComputeDxSpotLabelLayout
    // doesn't care which list it's laying out), own distinct bright green
    // color matching the globe widget's own digital-spot markers
    // (QRhiGlobe3DWidget::AddDigitalSpot) so the two features read as one
    // consistent "this is a decode, not a DX report" visual language.
    if (rulerActive && !_digitalSpots.empty()) {
        PaintSpotOverlay(painter, _digitalSpots, QColor(77, 243, 101), traceHeight);
    }

    if (rulerActive && !_isTx) {
        painter.save();
        painter.translate(0, traceHeight);
        PaintFrequencyRuler(painter, traceHeight);
        painter.restore();
    }

    if (rulerActive && _isTx && _txLook == TxLook::Instrument) {
        const double scale = TxScale();
        painter.save();
        painter.scale(scale, scale);
        PaintTxDbScale(painter, QRect(0, 0, static_cast<int>(width() / scale), static_cast<int>(traceHeight / scale)), _minDb, _maxDb);
        painter.restore();
    }

    // TX spectrum: the voice outline, the saved comparison, the status line and the mouse readout.
    if (rulerActive && _isTx) PaintTxCompare(painter, traceHeight);

    if (rulerActive && _isTx) {
        const double span = _rulerMaxHz - _rulerMinHz;
        const auto xOf = [&](double offsetHz) { return static_cast<int>((_tunedHz + offsetHz - _rulerMinHz) / span * width()); };
        if (_txFilterVisible && _txLook != TxLook::Waterfall) {
            const double scale = TxScale();
            const QRect trace(0, 0, static_cast<int>(width() / scale), static_cast<int>(traceHeight / scale));
            painter.save();
            painter.scale(scale, scale);
            if (_txEdgeDragLow) PaintTxEdgeHandle(painter, static_cast<int>(std::lround(xOf(_txFilterLowOffsetHz) / scale)), trace);
            if (_txEdgeDragHigh) PaintTxEdgeHandle(painter, static_cast<int>(std::lround(xOf(_txFilterHighOffsetHz) / scale)), trace);
            painter.restore();
        }
        const int waterfall = TxWaterfallHeight();
        if (waterfall > 0 && _fullMaxHz > _fullMinHz) {
            const QRect area(0, traceHeight, width(), waterfall);
            const int left = xOf(_fullMinHz - _tunedHz);
            _txWaterfall.Paint(painter, area, QRectF(left, area.top(), xOf(_fullMaxHz - _tunedHz) - left, area.height()));
        }
        const double scale = TxScale();
        painter.save();
        painter.translate(0, traceHeight + waterfall);
        painter.scale(scale, scale);
        const QRect bottom(0, 0, static_cast<int>(width() / scale), kTxBottomRowHeight);
        if (_txLook == TxLook::Instrument) {
            PaintTxHzScale(painter, bottom, _rulerMinHz - _tunedHz, _rulerMaxHz - _tunedHz, TxPassbandSide());
        } else if (_txFilterVisible) {
            QFont font = painter.font();
            font.setPixelSize(15);
            font.setBold(true);
            painter.setFont(font);
            painter.setPen(Qt::white);
            painter.drawText(bottom, Qt::AlignCenter, QString("%1 Hz").arg(std::lround(std::abs(_txFilterHighOffsetHz - _txFilterLowOffsetHz))));
        }
        painter.restore();
    }

    // TX spectrum on a HUD: a very faint outline so its extent can be seen on the see-through background.
    if (_isTx && _hudMode) {
        painter.resetTransform();
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.setPen(QPen(QColor(255, 255, 255, 40), 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(0, 0, width() - 1, height() - TxScaled(kTxBottomRowHeight) - 1);   // the Hz text row sits below the outline
    }

}

int SpectrumWidget::SpotLabelsBottomPx() const {
    if (_rulerMaxHz <= _rulerMinHz || (_dxSpots.empty() && _digitalSpots.empty())) return 0;
    const QFontMetrics fm(GetSpotFont());
    const int offset = RulerTopOffset();
    const int baseLabelY = SpotFirstBaselinePx(this, fm, fm.height() + 2, offset);
    return std::max(SpotsBottomPx(this, _dxSpots, _rulerMinHz, _rulerMaxHz, width(), fm, baseLabelY, offset),
                    SpotsBottomPx(this, _digitalSpots, _rulerMinHz, _rulerMaxHz, width(), fm, baseLabelY, offset));
}

int SpectrumWidget::RulerTopOffset() const {
    if (_rulerMaxHz <= _rulerMinHz) return 0;
    return _isTx ? TxReadingsHeight() + TxScaled(kTxTopStripHeight) : 0;
}

void SpectrumWidget::PaintTxTopStrip(QPainter& painter) {
    // The strip across the top (where the frequency readout used to be): the audio bandwidth in Hz between two end marks
    // (top row), and an audio Hz scale measured from the carrier (bottom row).
    const double span = _rulerMaxHz - _rulerMinHz;
    const int w = static_cast<int>(width() / TxScale());   // the painter is scaled to match
    if (span <= 0 || w < 2) return;

    QFont font = painter.font();
    font.setPixelSize(13);
    font.setBold(true);
    painter.setFont(font);
    const QFontMetrics fm(font);

    // The selectable widths: a tick at each width's far edge with its label; the current one highlighted. A label that would
    // run into the previous one is left out (its tick stays), more of them show as the view is zoomed in.
    // Three looks (right-click the TX spectrum to choose): 0 preset pills, 1 nested bands (default), 2 slider track.
    const QColor accent = GetTxFilterBarColor().lighter(130);
    if (TxStripStyle() == 0) {
        for (size_t i = 0; i < _txWidthMarkers.size(); ++i) {
            const QRect r = TxPillRect(i);
            if (r.isNull()) continue;
            const bool current = static_cast<int>(i) == _txWidthCurrent;
            painter.setPen(QPen(accent, 1));
            painter.setBrush(current ? accent : Qt::NoBrush);
            painter.drawRoundedRect(r, r.height() / 2.0, r.height() / 2.0);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(current ? QColor(0x20, 0x18, 0x00) : QColor(0xFF, 0xFF, 0xFF));
            painter.drawText(r, Qt::AlignCenter, _txWidthMarkers[i].label);
        }
    } else {
        // Slider track (style 2): a track from the carrier to the widest width, filled up to the current one.
        const int trackY = kTxTopStripHeight - 19;
        if (_txWidthStyle == 2 && !_txWidthMarkers.empty()) {
            const auto xOf = [&](double offsetHz) {
                return static_cast<int>(std::clamp((_tunedHz + offsetHz - _rulerMinHz) / span, 0.0, 1.0) * w);
            };
            double widest = 0.0;
            for (const auto& m : _txWidthMarkers) widest = std::max(widest, std::abs(m.edgeOffsetHz));
            const double sign = _txWidthMarkers.front().edgeOffsetHz < 0 ? -1.0 : 1.0;
            painter.setPen(QPen(QColor(0x5B, 0x71, 0x84), 3, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(xOf(0.0), trackY, xOf(sign * widest), trackY);
            if (_txWidthCurrent >= 0 && _txWidthCurrent < static_cast<int>(_txWidthMarkers.size())) {
                painter.setPen(QPen(accent, 3, Qt::SolidLine, Qt::RoundCap));
                painter.drawLine(xOf(0.0), trackY, xOf(_txWidthMarkers[static_cast<size_t>(_txWidthCurrent)].edgeOffsetHz), trackY);
            }
        }
        int lastLabelRight = -1000;
        int currentLeft = 0, currentRight = -1;
        if (_txWidthCurrent >= 0 && _txWidthCurrent < static_cast<int>(_txWidthMarkers.size())) {
            const auto& m = _txWidthMarkers[static_cast<size_t>(_txWidthCurrent)];
            const int labelW = fm.horizontalAdvance(m.label);
            const int x = static_cast<int>((_tunedHz + m.edgeOffsetHz - _rulerMinHz) / span * w);
            currentLeft = std::clamp(x - labelW / 2, 0, std::max(0, w - labelW));
            currentRight = currentLeft + labelW;
        }
        for (size_t i = 0; i < _txWidthMarkers.size(); ++i) {
            const double hz = _tunedHz + _txWidthMarkers[i].edgeOffsetHz;
            if (hz < _rulerMinHz || hz > _rulerMaxHz) continue;
            const int x = static_cast<int>((hz - _rulerMinHz) / span * w);
            const bool current = static_cast<int>(i) == _txWidthCurrent;
            if (_txWidthStyle == 2) {
                if (current) {
                    painter.setPen(QPen(QColor(0x0D, 0x1B, 0x26), 2));
                    painter.setBrush(accent);
                    painter.drawEllipse(QPoint(x, trackY), 7, 7);
                    painter.setBrush(Qt::NoBrush);
                } else {
                    painter.setPen(QPen(QColor(0x9F, 0xB0, 0xBF), 1));
                    painter.drawLine(x, trackY - 5, x, trackY + 5);
                }
            } else {
                painter.setPen(QPen(current ? QColor(0xFF, 0xFF, 0xFF) : QColor(0x90, 0x90, 0x90), current ? 2 : 1));
                painter.drawLine(x, kTxTopStripHeight - 11, x, kTxTopStripHeight - 1);
            }
            const int labelW = fm.horizontalAdvance(_txWidthMarkers[i].label);
            const int labelX = std::clamp(x - labelW / 2, 0, std::max(0, w - labelW));
            if (!current && (labelX < lastLabelRight + 10 || (currentRight >= 0 && labelX < currentRight + 8 && labelX + labelW + 8 > currentLeft)))
                continue;
            painter.setPen(QPen(current ? QColor(0xFF, 0xFF, 0xFF) : QColor(0xFF, 0xD8, 0x70)));
            painter.drawText(labelX, _txWidthStyle == 2 ? kTxTopStripHeight - 2 : kTxTopStripHeight - 14, _txWidthMarkers[i].label);
            lastLabelRight = labelX + labelW;
        }
    }

}

void SpectrumWidget::PaintSpotOverlay(QPainter& painter, const std::vector<SpectrumSpot>& spots, const QColor& color,
                                        int traceHeight) {
    painter.setPen(QPen(color, 1));
    QFont spotFont = GetSpotFont();
    painter.setFont(spotFont);
    QFontMetrics fm(spotFont);
    int baseLabelY = SpotFirstBaselinePx(this, fm, fm.height() + 2, RulerTopOffset());
    int rowHeight = fm.height() + 2;
    const float dbRange = std::max(1e-3f, _maxDb - _minDb);
    auto placements = ComputeDxSpotLabelLayout(spots, _rulerMinHz, _rulerMaxHz, width(), fm, DxLabelKeepClearRects(this), baseLabelY, RulerTopOffset());
    if (SpotFollowSignal()) {
        const int offset = RulerTopOffset();
        const auto placed = _spotFollower.Place(placements, fm, offset + baseLabelY, offset + traceHeight, DxLabelKeepClearRects(this),
            SpotSignalY(_pixels, _peakHoldEnabled ? &_peakHoldValues : nullptr, width(), traceHeight, _minDb, _maxDb, offset), &spots == &_dxSpots);
        NotePainted(placed, color, spotFont);
        PaintFollowedSpots(painter, placed, offset);
        return;
    }
    // Two-pass draw, 2026-08-28 (user first: "stacked row of spotted
    // call signs does the line need to show behind them all rather
    // than start the line below the last one listed", then
    // corrected: "no have the lines start below the last listed spot
    // in a row") - every spot's tick line now starts below the
    // DEEPEST row its own local stack reaches (p.tickStartRow,
    // ComputeDxSpotLabelLayout/spectrum_spot.hpp), clearing every
    // label in that stack entirely rather than starting at its own
    // row (the old behavior, which let a shallower spot's line run
    // behind/through the label(s) stacked below it) or at the stack's
    // top (this feature's own first, corrected attempt). Lines are
    // still drawn in a first pass, text in a second, so a line is
    // never composited on top of any label regardless.
    for (const auto& p : placements) {
        int lineTopY = baseLabelY + p.tickStartRow * rowHeight + 2;
        // Tick stops at the trace itself, not a generic fixed depth
        // (2026-08-28 - user: "the lines on the spots in the spectrum
        // can then be made so they stop on the top of the traces").
        // Same dB->Y lookup the pre-fixed-row version used (see
        // c324aef's own diff) - the label's Y is still fixed, only the
        // tick's endpoint tracks the real signal again.
        int tickBottomY = traceHeight;
        if (!_pixels.empty()) {
            double fraction = std::clamp((p.freqHz - _rulerMinHz) / (_rulerMaxHz - _rulerMinHz), 0.0, 1.0);
            auto idx = static_cast<size_t>(fraction * static_cast<double>(_pixels.size() - 1));
            float db = std::isfinite(_pixels[idx]) ? std::clamp(_pixels[idx], _minDb, _maxDb) : _minDb;   // NaN would make the int cast undefined
            tickBottomY = static_cast<int>(traceHeight - (db - _minDb) / dbRange * traceHeight);
        }
        if (tickBottomY > lineTopY) PaintSpotLine(painter, p.x, lineTopY, tickBottomY);   // a signal reaching above the names needs no line
        const int down = RulerTopOffset();
        NotePainted({{p.freqHz, p.label, p.x, p.textX, p.textWidth, down + baseLabelY + p.row * rowHeight, down + lineTopY, down + tickBottomY, true, {}, p.newUntilMs}}, color, spotFont);
    }
    for (const auto& p : placements) {
        int labelY = baseLabelY + p.row * rowHeight;
        PaintSpotName(painter, p, labelY);
    }
}

double SpectrumWidget::ChooseNiceTickStepHz(double visibleSpanHz, int targetTickCount) {
    // Classic 1/2/5-x-power-of-ten axis-tick heuristic (matplotlib/Excel's
    // own family) so the ruler shows round steps (10kHz, 2kHz) instead of
    // an ugly exact division.
    if (visibleSpanHz <= 0 || targetTickCount < 1) return 1000.0;
    double rawStep = visibleSpanHz / targetTickCount;
    double magnitude = std::pow(10.0, std::floor(std::log10(rawStep)));
    double normalized = rawStep / magnitude;
    double niceNormalized = normalized <= 1.0 ? 1.0 : normalized <= 2.0 ? 2.0 : normalized <= 5.0 ? 5.0 : 10.0;
    return niceNormalized * magnitude;
}

QString SpectrumWidget::FormatRulerLabel(double frequencyHz, double stepHz) {
    // MHz-prefixed, precision scaled to the tick step so adjacent ticks
    // never round to the same text.
    int decimals = stepHz >= 1000 ? 3 : stepHz >= 100 ? 4 : stepHz >= 10 ? 5 : 6;
    return QString::number(frequencyHz / 1'000'000.0, 'f', decimals);
}

void SpectrumWidget::PaintFrequencyRuler(QPainter& painter, int /*traceHeight*/) {
    // traceHeight parameter kept (unused) rather than touching the header
    // declaration - see this method's own 2026-09-04 top-of-widget remarks,
    // paintEvent's own call site, for why this no longer needs it (drawn
    // in the untranslated 0..kRulerHeight strip now, not traceHeight+).
    const int w = width();
    if (w < 2) return;

    // Solid black backing, 2026-09-05 (user: "can we have a black filled
    // background so the ruler text can be read") - PaintBackground already
    // painted this same top strip with whatever spectrum background
    // gradient/color is active before this function runs (see paintEvent's
    // own call order), so a bright preset could wash the label text out.
    // Filled unconditionally, before the tick/label loop, so it sits
    // beneath both.
    // The TX spectrum's ruler is left see-through: the spectrum background shows behind it.
    if (!_isTx) painter.fillRect(0, 0, w, kRulerHeight, Qt::black);

    // Band-plan colour bar, 2026-09-28 - drawn BEFORE the ticks/labels so
    // it sits in its own reserved bottom slice (kTickAreaHeight..
    // kRulerHeight) without touching the tick/label geometry below, which
    // is unchanged from before this strip existed.
    PaintBandSegments(painter);

    double spanHz = _rulerMaxHz - _rulerMinHz;
    double stepHz = ChooseNiceTickStepHz(spanHz, kRulerTargetTickCount);
    double firstTick = std::ceil(_rulerMinHz / stepHz) * stepHz;

    painter.setPen(QPen(QColor(0x60, 0x60, 0x60), 1));
    QFont font = painter.font();
    font.setPixelSize(10);
    font.setBold(true); // 2026-09-04 - see this method's own label-color remarks below
    painter.setFont(font);

    // Ticks/labels keep the exact same geometry they had when kRulerHeight
    // was 18 (before the band-segment bar grew it to 23) - kTickAreaHeight
    // is that original value, so this loop is otherwise byte-identical to
    // before.
    const int kTickAreaHeight = kRulerHeight - kBandSegmentBarHeight;
    for (double freq = firstTick; freq <= _rulerMaxHz; freq += stepHz) {
        double fraction = (freq - _rulerMinHz) / spanHz;
        int x = static_cast<int>(std::clamp(fraction, 0.0, 1.0) * w);

        // Brightened 2026-09-04 (user: "frequency ruler along the bottom
        // of the spectrum traces is very hard to see") - the old tick
        // (0x60 grey) and label (muted 0xC8B050 gold) were both too low-
        // contrast against this widget's own near-black background.
        // Moved to the top strip the same night (user: "can the frequency
        // ruler be moved to the top... like a known-good reference implementation") - tick now hangs DOWN
        // from just under the label to the trace's own top edge, instead
        // of rising up from the trace's bottom edge.
        painter.setPen(QPen(QColor(0x90, 0x90, 0x90), 1));
        painter.drawLine(x, kTickAreaHeight - 7, x, kTickAreaHeight - 2);

        painter.setPen(QPen(QColor(0xFF, 0xD8, 0x70)));
        QString label = FormatRulerLabel(freq, stepHz);
        int labelWidth = painter.fontMetrics().horizontalAdvance(label);
        int labelX = std::clamp(x - labelWidth / 2, 0, std::max(0, w - labelWidth));
        painter.drawText(labelX, 12, label);
    }
}

void SpectrumWidget::PaintBandSegments(QPainter& painter) {
    // Band Plan region selector, 2026-09-28 (user: "IARU Regions can we
    // add those so the user can select the band plan for their country but
    // also keep an option to use extended mode with no limits") - shared
    // qApp property (int, hl2::gui::BandPlanRegion), same "single global
    // value, direct qApp->property read" convention as SpectrumGridEnabled
    // (paintEvent's own grid-draw gate) rather than a per-instance setter -
    // this is a static reference overlay, not a live per-receiver
    // preference like opacity/lighting. Extended's own segment list is
    // always empty (BandPlanSegmentsForRegion), so the loop below just
    // draws nothing for it - no separate "enabled" boolean needed any more,
    // replaced by this combo (settings_window.cpp).
    QVariant regionVar = qApp->property("BandPlanRegion");
    auto region = static_cast<hl2::gui::BandPlanRegion>(regionVar.isValid() ? regionVar.toInt() : 0);

    const int w = width();
    if (w < 2 || _rulerMaxHz <= _rulerMinHz) return;
    const int barTop = kRulerHeight - kBandSegmentBarHeight;
    const double spanHz = _rulerMaxHz - _rulerMinHz;

    QFont labelFont = painter.font();
    labelFont.setPixelSize(9);
    labelFont.setBold(true);
    QFontMetrics labelFm(labelFont);

    for (const auto& seg : hl2::gui::BandPlanSegmentsForRuler(region, _rulerMinHz, _rulerMaxHz)) {
        // Skip segments entirely outside the visible ruler span - same
        // early-out shape as every other Hz-range overlay in this file
        // (TX/RX filter shading above).
        if (seg.HighHz <= _rulerMinHz || seg.LowHz >= _rulerMaxHz) continue;
        double loFraction = std::clamp((static_cast<double>(seg.LowHz) - _rulerMinHz) / spanHz, 0.0, 1.0);
        double hiFraction = std::clamp((static_cast<double>(seg.HighHz) - _rulerMinHz) / spanHz, 0.0, 1.0);
        int loX = static_cast<int>(loFraction * w);
        int hiX = static_cast<int>(hiFraction * w);
        if (hiX <= loX) continue; // sub-pixel at this zoom level - nothing meaningful to draw
        auto rgb = hl2::gui::BandSegmentModeColor(seg.Mode);
        painter.fillRect(loX, barTop, hiX - loX, kBandSegmentBarHeight, QColor(rgb[0], rgb[1], rgb[2]));

        // Mode label, 2026-09-28 (user: "i see the different colours just
        // no labels") - centered on the drawn (already clamped/clipped)
        // segment rect, white for readability against all 4 fairly
        // saturated bar colours. Only drawn when it actually fits with a
        // little padding - skipped (colour-only) on a segment too narrow
        // at the current zoom, same "nothing meaningful to draw" call as
        // the bar itself just above, rather than overflowing into its
        // neighbour.
        QString label = seg.Label ? QString::fromLatin1(seg.Label) : hl2::gui::BandSegmentModeLabel(seg.Mode);
        int labelWidth = labelFm.horizontalAdvance(label);
        if (labelWidth + 6 <= hiX - loX) {
            painter.setFont(labelFont);
            painter.setPen(QColor(0xFF, 0xFF, 0xFF));
            int textX = loX + (hiX - loX - labelWidth) / 2;
            int textY = barTop + (kBandSegmentBarHeight + labelFm.ascent() - labelFm.descent()) / 2;
            painter.drawText(textX, textY, label);
        }
    }
}

int SpectrumWidget::TraceHeightPixels() const {
    bool rulerActive = _rulerMaxHz > _rulerMinHz;
    // TX: no frequency ruler (removed at the user's request); only the bandwidth strip across the top takes room.
    return rulerActive ? std::max(1, height() - (_isTx ? TxReadingsHeight() + TxScaled(kTxTopStripHeight) + TxWaterfallHeight() + TxScaled(kTxBottomRowHeight) : kRulerHeight))
                       : height();
}

int SpectrumWidget::NoiseFloorLineY(int traceHeight) const {
    if (_maxDb <= _minDb) return traceHeight;
    float db = std::clamp(static_cast<float>(_noiseFloorDb), _minDb, _maxDb);
    return static_cast<int>(traceHeight - (db - _minDb) / (_maxDb - _minDb) * traceHeight);
}

void SpectrumWidget::PaintNoiseFloorLine(QPainter& painter, int traceHeight) {
    if (_maxDb <= _minDb) return;
    const int w = width();
    int y = NoiseFloorLineY(traceHeight);
    // User-customizable color, 2026-08-21 (user: "add a custom colour user
    // defined for the noise floor level line") - live qApp property (see
    // SettingsWindow's own GUI tab remarks), same read-a-property pattern
    // as GetTraceColor/GetSpectrumFillColor use elsewhere in this file.
    // Amber (#e0a020) is the shipped default - distinct from both the
    // grid's grey and Peak Hold's own pale overlay color out of the box.
    // Alpha stays fixed at 200 (not user-configurable) - a dashed style
    // (also fixed) is what reads as "measurement", not "signal", not the
    // exact color chosen.
    QVariant colorVar = qApp->property("NoiseFloorLineColor");
    QColor lineColor = colorVar.isValid() ? QColor(colorVar.toString()) : QColor(0xE0, 0xA0, 0x20);
    if (!lineColor.isValid()) lineColor = QColor(0xE0, 0xA0, 0x20);
    lineColor.setAlpha(200);
    painter.setPen(QPen(lineColor, 1, Qt::DashLine));
    painter.drawLine(0, y, w, y);
}

void SpectrumWidget::PaintDbGrid(QPainter& painter, int traceHeight) {
    const int w = width();
    const float dbRange = _maxDb - _minDb;
    constexpr float kDbStep = 20.0f; // 8 lines across the full -140..0dB range - matches this app's own axis-step conventions elsewhere (EqCurveWidget's own 5dB-on-a-40dB-span uses the same "handful of round reference lines" idea)

    QFont font = painter.font();
    font.setPixelSize(9);
    painter.setFont(font);

    for (float db = _maxDb; db >= _minDb; db -= kDbStep) {
        int y = static_cast<int>(traceHeight - (db - _minDb) / dbRange * traceHeight);
        painter.setPen(QPen(SpectrumGridLineColor(), 1));
        painter.drawLine(0, y, w, y);
        painter.setPen(QColor(0x60, 0x60, 0x60));
        painter.drawText(4, std::max(font.pixelSize(), y - 2), QString("%1").arg(static_cast<int>(db)));
    }
}

void SpectrumWidget::PaintFrequencyGridLines(QPainter& painter, int traceHeight) {
    const int w = width();
    if (w < 2) return;

    // Same tick positions as PaintFrequencyRuler - kept as two separate
    // loops (not a shared position list) since one draws in the ruler
    // strip below traceHeight and this one draws above it; duplicating the
    // ~4-line loop was simpler than threading a position array between
    // methods with otherwise-unrelated painting concerns.
    double spanHz = _rulerMaxHz - _rulerMinHz;
    double stepHz = ChooseNiceTickStepHz(spanHz, kRulerTargetTickCount);
    double firstTick = std::ceil(_rulerMinHz / stepHz) * stepHz;

    painter.setPen(QPen(SpectrumGridLineColor(), 1));
    for (double freq = firstTick; freq <= _rulerMaxHz; freq += stepHz) {
        double fraction = (freq - _rulerMinHz) / spanHz;
        int x = static_cast<int>(std::clamp(fraction, 0.0, 1.0) * w);
        painter.drawLine(x, 0, x, traceHeight);
    }
}

void SpectrumWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    // TX width markers across the top: a click picks that width.
    if (const int marker = TxWidthMarkerAt(event->pos()); marker >= 0) {
        emit TxWidthMarkerClicked(marker);
        return;
    }
    // TX bandwidth edge drag (TX spectrum): a press on a grabbable edge starts the drag and is never a tune click.
    if (const int edge = TxEdgeAt(event->pos().x()); edge != 0) {
        _draggingTxEdge = edge;
        _lastTxDragOffsetHz = edge > 0 ? _txFilterHighOffsetHz : _txFilterLowOffsetHz; // a bare click without a move changes nothing
        return;
    }
    // Show Noise Floor drag, 2026-08-21 - see NoiseFloorDragged's own
    // remarks. Checked FIRST, before the existing tune-click bookkeeping
    // below - a press near the line wins outright, never falls through to
    // become a tune click even if the user doesn't end up moving the
    // mouse (a bare click on the line just nudges it to that exact y,
    // which is fine/expected drag behavior, not surprising).
    if (_noiseFloorEnabled) {
        // Real bug fix, 2026-09-04 - see HitTestDxSpot's own identical
        // remarks (this file) for why raw mouse coordinates need this
        // offset now that paintEvent translates everything below the
        // ruler strip down by kRulerHeight.
        int topOffset = RulerTopOffset();
        int lineY = topOffset + NoiseFloorLineY(TraceHeightPixels());
        if (std::abs(event->pos().y() - lineY) <= kNoiseFloorHitTolerancePixels) {
            _draggingNoiseFloor = true;
            return;
        }
    }
    _mouseDown = true;
    _dragMoved = false;
    _mouseDownPos = event->pos();
}

void SpectrumWidget::mouseMoveEvent(QMouseEvent* event) {
    if (_isTx) {
        _txPointer = event->pos();
        update();
    }
    if (_draggingTxEdge != 0) {
        if (width() > 0 && _rulerMaxHz > _rulerMinHz) {
            const double hz = _rulerMinHz + std::clamp(static_cast<double>(event->pos().x()) / width(), 0.0, 1.0) * (_rulerMaxHz - _rulerMinHz);
            _lastTxDragOffsetHz = hz - _tunedHz;
            emit TxFilterEdgeDragged(_lastTxDragOffsetHz, _draggingTxEdge > 0, false);
        }
        return;
    }
    if (_txEdgeDragLow || _txEdgeDragHigh) {
        if (TxEdgeAt(event->pos().x()) != 0) setCursor(Qt::SizeHorCursor);
        else unsetCursor();
    }
    if (_draggingNoiseFloor) {
        int traceHeight = TraceHeightPixels();
        if (traceHeight <= 0 || _maxDb <= _minDb) return;
        // Real bug fix, 2026-09-04 - see mousePressEvent's own identical
        // remarks just above.
        int topOffset = RulerTopOffset();
        double frac = std::clamp(1.0 - static_cast<double>(event->pos().y() - topOffset) / traceHeight, 0.0, 1.0);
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
    if (!_mouseDown) return;
    QPoint delta = event->pos() - _mouseDownPos;
    if (std::abs(delta.x()) > kDragThresholdPixels || std::abs(delta.y()) > kDragThresholdPixels) {
        _dragMoved = true;
    }
    if (!_isTx && StartsScaleDrag(delta.x(), delta.y())) {
        _scaleDragging = true;
        _dragMoved = true;
        setCursor(Qt::SizeVerCursor);
        emit ScaleDragged(0, true);
        emit ScaleDragged(delta.y(), false);
    }
}

void SpectrumWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    if (_draggingTxEdge != 0) {
        const bool high = _draggingTxEdge > 0;
        _draggingTxEdge = 0;
        emit TxFilterEdgeDragged(_lastTxDragOffsetHz, high, true); // let go: now the width is really applied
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
    if (!_mouseDown) return;
    bool wasDrag = _dragMoved;
    _mouseDown = false;
    _dragMoved = false;
    if (wasDrag || width() <= 0) return;
    // DX spot click-to-tune, 2026-08-27 (user: "do the logbook click-to-
    // tune spectrum spots too") - checked BEFORE the regular fractional
    // tune-click below, same "more specific interaction wins outright"
    // precedent as the noise-floor-drag check in mousePressEvent above.
    if (auto spotFreqHz = HitTestDxSpot(event->pos())) {
        emit SpotTuneRequested(*spotFreqHz);
        return;
    }
    double fractionX = std::clamp(static_cast<double>(event->pos().x()) / width(), 0.0, 1.0);
    emit TuneRequested(fractionX);
}

std::optional<double> SpectrumWidget::HitTestDxSpot(const QPoint& pos) const {
    if (_dxSpots.empty() || _rulerMaxHz <= _rulerMinHz || width() <= 0) return std::nullopt;
    QFont spotFont = GetSpotFont();
    QFontMetrics fm(spotFont);
    if (SpotFollowSignal()) return _spotFollower.HitTest(pos, fm);
    constexpr int kHitToleranceX = 12; // generous - a flag+callsign label is a small target
    int baseLabelY = SpotFirstBaselinePx(this, fm, fm.height() + 2, RulerTopOffset());
    int rowHeight = fm.height() + 2;
    int traceHeight = TraceHeightPixels();
    const float dbRange = std::max(1e-3f, _maxDb - _minDb);
    auto placements = ComputeDxSpotLabelLayout(_dxSpots, _rulerMinHz, _rulerMaxHz, width(), fm, DxLabelKeepClearRects(this), baseLabelY, RulerTopOffset());
    // Real bug fix, 2026-09-04 - paintEvent now paints the ruler in an
    // untranslated top strip, then does painter.translate(0, kRulerHeight)
    // before anything else (including these DX spot labels/ticks) draws -
    // see paintEvent's own "ruler moved to the top" remarks. Mouse events
    // give raw, untranslated widget coordinates, so this hit test has to
    // add that same offset itself or every click would miss by
    // kRulerHeight pixels (this function is only reached once the early
    // return above has already confirmed the ruler IS active).
    const int topOffset = RulerTopOffset();
    for (const auto& p : placements) {
        if (std::abs(pos.x() - p.x) > kHitToleranceX) continue;
        int labelY = topOffset + baseLabelY + p.row * rowHeight;
        // Matches paintEvent's own per-spot tickBottomY (2026-08-28) - see
        // its remarks.
        int tickBottomY = topOffset + traceHeight;
        if (!_pixels.empty()) {
            double fraction = std::clamp((p.freqHz - _rulerMinHz) / (_rulerMaxHz - _rulerMinHz), 0.0, 1.0);
            auto idx = static_cast<size_t>(fraction * static_cast<double>(_pixels.size() - 1));
            float db = std::isfinite(_pixels[idx]) ? std::clamp(_pixels[idx], _minDb, _maxDb) : _minDb;   // NaN would make the int cast undefined
            tickBottomY = topOffset + static_cast<int>(traceHeight - (db - _minDb) / dbRange * traceHeight);
        }
        // Clickable band spans from just above the label text down to the
        // tick's own bottom - covers the tick line AND the label above it
        // in one check.
        if (pos.y() >= labelY - fm.height() - 4 && pos.y() <= tickBottomY + 4) return p.freqHz;
    }
    return std::nullopt;
}

QFont SpectrumWidget::GetSpotFont() const {
    // See this method's own header remarks for the full 2026-09-05
    // history. Falls back to the original hardcoded values (this widget's
    // own base font, 8pt) when unset.
    QString family = qApp->property("SpotFontFamily").toString();
    QFont spotFont = family.isEmpty() ? font() : QFont(family);
    QVariant sizeVar = qApp->property("SpotFontSize");
    spotFont.setPointSizeF(sizeVar.isValid() && sizeVar.toDouble() > 0 ? sizeVar.toDouble() : 8.0);
    return spotFont;
}

QColor SpectrumWidget::GetSpotTextColor() const {
    QString colorName = qApp->property("SpotTextColor").toString();
    QColor color(colorName);
    return color.isValid() ? color : QColor(0, 220, 255);
}

void SpectrumWidget::wheelEvent(QWheelEvent* event) {
    // angleDelta().y() is in eighths of a degree, +-120 per standard wheel
    // "notch" - dividing by 120 gives whole notches (fractional for high-
    // res/trackpad wheels, which is fine, we just want the sign/magnitude).
    int numSteps = static_cast<int>(event->angleDelta().y() / 120.0);
    if (numSteps == 0) return;

    // TX spectrum: the wheel zooms the frequency axis around the pointer (1x to 16x, 1.25 per notch) instead of tuning.
    if (_isTx && _txLook == TxLook::Analyser) {
        event->accept();
        return;
    }
    if (_isTx) {
        const double oldWidth = _viewHiFrac - _viewLoFrac;
        const double newWidth = std::clamp(oldWidth / std::pow(1.25, numSteps), 1.0 / 16.0, 1.0);
        const double pointerFrac = std::clamp(event->position().x() / std::max(1, width()), 0.0, 1.0);
        const double anchor = _viewLoFrac + pointerFrac * oldWidth; // the frequency under the pointer stays put
        _viewLoFrac = std::clamp(anchor - pointerFrac * newWidth, 0.0, 1.0 - newWidth);
        _viewHiFrac = _viewLoFrac + newWidth;
        _txUserZoomed = true;
        ApplyTxZoom();
        update();
        event->accept();
        return;
    }

    // Matches a known-good reference implementation's own Console_MouseWheel exactly (2026-08-28) - see
    // FrequencyStepRequested's own remarks. Direction is the reference implementation's default
    // (scroll up tunes up, angleDelta().y() > 0 == scroll up on Windows -
    // no reversal, no Ctrl-coarse modifier; Shift still divides the step
    // by 10 for fine tuning, matching a known-good reference implementation's own Shift behavior).
    double stepHz = _baseStepHz;
    if (event->modifiers() & Qt::ShiftModifier) stepHz = _baseStepHz / 10.0;

    emit FrequencyStepRequested(numSteps, stepHz);
    event->accept();
}

bool SpectrumWidget::event(QEvent* ev) {
    if (_isTx && ev->type() == QEvent::ToolTip && static_cast<QHelpEvent*>(ev)->pos().y() >= RulerTopOffset()) return true;
    if (ev->type() == QEvent::Gesture) {
        auto* gestureEvent = static_cast<QGestureEvent*>(ev);
        if (auto* pinch = static_cast<QPinchGesture*>(gestureEvent->gesture(Qt::PinchGesture))) {
            HandlePinchGesture(pinch);
            return true;
        }
    }
    return QWidget::event(ev);
}

void SpectrumWidget::HandlePinchGesture(QPinchGesture* gesture) {
    // scaleFactor() is the INCREMENTAL change since the last gesture
    // update (not cumulative like totalScaleFactor()) - matches this
    // widget's own "emit deltas, not absolute state" contract. Only
    // acts on updates that actually changed scale - a pinch gesture
    // also fires for pure two-finger pan (centerPoint moving with
    // scaleFactor staying ~1.0), which centerPoint's own delta below
    // already covers without a redundant zoom nudge.
    double zoomDelta = 0.0;
    if (gesture->changeFlags() & QPinchGesture::ScaleFactorChanged) {
        zoomDelta = gesture->scaleFactor() - 1.0;
    }

    double panDeltaFraction = 0.0;
    if (width() > 0) {
        QPointF delta = gesture->centerPoint() - gesture->lastCenterPoint();
        panDeltaFraction = delta.x() / width();
    }

    if (zoomDelta != 0.0 || panDeltaFraction != 0.0) emit PinchZoomPanRequested(zoomDelta, panDeltaFraction);
}

void SpectrumWidget::PaintBackground(QPainter& painter) {
    if (_hudMode) {   // on a HUD: no gradient, picture or video, just the group's Backing
        painter.fillRect(rect(), QColor(0, 0, 0, std::clamp(_hudBacking, 0, 80) * 255 / 100));
        if (_bgVideoTimer) _bgVideoTimer->stop();
        _bgVideo.reset();
        return;
    }
    // Spectrum background custom styling, 2026-08-15 (user: "add a custom
    // colour gradient option for the spectrum background / custom image").
    // REWRITTEN 2026-09-04 (user: "ideally i would want a custom gradient
    // the same as the others for the background") - a real user-editable
    // CustomGradient (via GradientBoxWidget::Mode::Editable, same library
    // fill/meters/3D-terrain already use) checked first, falling back to a
    // built-in preset's own multi-stop table (BuiltinSpectrumBgGradientStops,
    // custom_gradient.hpp) - same "library gradient or builtin stops, same
    // multi-stop ObjectBoundingMode render path either way" pattern already
    // proven for the spectrum FILL just below in this same file.
    QString libraryBgId = BgProperty("SpectrumBgGradientSelectedId", "SpectrumBgGradientSelectedIdRx2", "SpectrumBgGradientSelectedIdTx").toString();
    const CustomGradient* libraryBgGradient = libraryBgId.isEmpty()
        ? nullptr
        : CustomGradientLibrary::Instance().FindById(libraryBgId);

    std::vector<GradientStop> bgStops;
    if (libraryBgGradient) {
        bgStops = libraryBgGradient->stops;
    } else {
        QString preset = BgProperty("SpectrumBgPresetName", "SpectrumBgPresetNameRx2", "SpectrumBgPresetNameTx").toString();
        if (preset.isEmpty()) preset = "Black";
        bgStops = BuiltinSpectrumBgGradientStops(preset);
    }
    std::sort(bgStops.begin(), bgStops.end(),
        [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });

    // The gradient is made once as a dithered picture (and again only when the size or the colours change): a plain QLinearGradient shows flat stripes
    // wherever the colours change gently (2026-11-03, see dithered_gradient.hpp).
    for (auto& s : bgStops) s.offset = std::clamp(s.offset, 0.0, 1.0);
    const qreal gradientDpr = devicePixelRatioF();
    // The gradient only changes from top to bottom, so one narrow tile as tall as the widget is repeated across it (a full-size picture would be
    // about 30 MB per spectrum at 4K). The noise pattern has no visible period.
    const QSize gradientSize(std::max(1, static_cast<int>(std::lround(64.0 * gradientDpr))), std::max(1, static_cast<int>(std::lround(height() * gradientDpr))));
    bool sameStops = _bgGradientStops.size() == bgStops.size();
    for (size_t i = 0; sameStops && i < bgStops.size(); ++i) {
        sameStops = _bgGradientStops[i].offset == bgStops[i].offset && _bgGradientStops[i].r == bgStops[i].r &&
                    _bgGradientStops[i].g == bgStops[i].g && _bgGradientStops[i].b == bgStops[i].b;
    }
    if (_bgGradientTile.isNull() || !sameStops || _bgGradientTileSize != gradientSize) {
        _bgGradientTile = QPixmap::fromImage(MakeDitheredVerticalGradient(bgStops, gradientSize));
        _bgGradientTile.setDevicePixelRatio(gradientDpr);
        _bgGradientTileSize = gradientSize;
        _bgGradientStops = bgStops;
    }
    painter.drawTiledPixmap(rect(), _bgGradientTile);

    // Background picture or live video wallpaper for this receiver (see spectrum_bg_image.hpp, video_background.hpp): scaled to fill without
    // stretching, drawn over the gradient.
    const SpectrumBgImageSetting bgImage = _isTx ? ReadSpectrumBgImageSettingTx() : ReadSpectrumBgImageSetting(_isRx2);
    if (bgImage.path != _bgSettingPath) {   // whether it is a video is worked out once per file, not on every paint
        _bgSettingPath = bgImage.path;
        _bgSettingIsVideo = !bgImage.path.isEmpty() && VideoBackground::IsVideoFile(bgImage.path);
    }
    QImage bgFrame;
    bool stillPicture = false;
    if (_bgSettingIsVideo) {
        if (!_bgVideo || bgImage.path != _bgImageCachePath) {   // join the shared decoder once per file
            _bgVideo = VideoBackground::Acquire(bgImage.path);
            _bgImageCachePath = bgImage.path;
        }
        if (!_bgVideoTimer) {   // keep the picture moving even when no new spectrum data arrives to repaint it
            _bgVideoTimer = new QTimer(this);
            _bgVideoTimer->setInterval(33);
            connect(_bgVideoTimer, &QTimer::timeout, this, [this] { if (isVisible()) update(); });
        }
        if (!_bgVideoTimer->isActive()) _bgVideoTimer->start();
        bgFrame = _bgVideo->Frame();
    } else {
        _bgVideo.reset();
        if (_bgVideoTimer) _bgVideoTimer->stop();
        if (!bgImage.path.isEmpty()) {
            if (bgImage.path != _bgImageCachePath) {   // loaded once, not on every repaint
                _bgImageCache = QImage(bgImage.path);
                _bgImageCachePath = bgImage.path;
            }
            stillPicture = !_bgImageCache.isNull();
        }
    }
    if (stillPicture) {
        // A still picture is cropped and scaled to the display ONCE (and again only when the size or the picture changes), not on every
        // repaint - painting a large photo scaled down 60 times a second was the slowest part of a repaint.
        const qreal dpr = devicePixelRatioF();
        const QSize target = (QSizeF(rect().size()) * dpr).toSize();
        if (_bgScaled.isNull() || _bgScaledTarget != target || _bgScaledPath != bgImage.path) {
            const QRect source = CoverSourceRect(_bgImageCache.size(), target).toAlignedRect().intersected(_bgImageCache.rect());
            _bgScaled = QPixmap::fromImage(_bgImageCache.copy(source).scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
            _bgScaled.setDevicePixelRatio(dpr);
            _bgScaledTarget = target;
            _bgScaledPath = bgImage.path;
        }
        painter.setOpacity(bgImage.opacity);
        painter.drawPixmap(QPoint(0, 0), _bgScaled);
        painter.setOpacity(1.0);
    } else if (!bgFrame.isNull()) {
        painter.setOpacity(bgImage.opacity);   // low by default so the grid and trace stay easy to see
        painter.drawImage(QRectF(rect()), bgFrame, CoverSourceRect(bgFrame.size(), rect().size()));
        painter.setOpacity(1.0);               // full opacity again for what is drawn next
    }
}

QColor SpectrumWidget::GetTraceColor() const {
    // Spectrum trace color preset selection, 2026-08-15 (user: "add a
    // custom graident for the spectrum traces").
    QString preset = BgProperty("SpectrumTracePreset", "SpectrumTracePresetRx2", "SpectrumTracePresetTx").toString();
    if (preset.isEmpty()) preset = "Bright Green";

    if (preset == "Cyan") {
        return QColor(0, 255, 255); // Bright cyan
    } else if (preset == "Yellow") {
        return QColor(255, 255, 0); // Bright yellow
    } else if (preset == "White") {
        return QColor(255, 255, 255); // White
    } else if (preset == "Custom") {
        // User-defined trace color, 2026-08-15 (user: "custom gradient fill
        // option that can be user defined for the trace") - picked via
        // QColorDialog in GUI Settings, stored as a #RRGGBB name string.
        // OpenGLSpectrumRenderer::GetTraceColorFromSettings reads the SAME
        // property so CPU/GPU stay in sync.
        QString customName = BgProperty("SpectrumTraceCustomColor", "SpectrumTraceCustomColorRx2", "SpectrumTraceCustomColorTx").toString();
        return customName.isEmpty() ? QColor(255, 200, 0) : QColor(customName);
    } else {
        // Bright Green (Default)
        return QColor(60, 255, 60);
    }
}

QColor SpectrumWidget::GetRxFilterBarColor() const {
    // RX passband bar color picker, 2026-09-05 (user: "the band width bar
    // can we add a colour picker for that") - falls back to the original
    // hardcoded teal (0x3a, 0xd7, 0xd0) when unset, matching this feature's
    // color before this fix. OpenGLSpectrumRenderer/QRhiSpectrumRenderer's
    // own identical methods read the same property so all 3 renderers
    // stay in sync from one GUI Settings picker.
    return RxBandwidthBarColor(_isRx2); // RX2 has its own color setting, following RX1's until set (spectrum_grid_style.hpp)
}

QColor SpectrumWidget::GetTxFilterBarColor() const {
    // TX passband bar color picker - see GetRxFilterBarColor's own remarks
    // just above for the full history. Falls back to the original
    // hardcoded orange (255, 165, 0).
    QString colorName = qApp->property("TxFilterBarColor").toString();
    QColor color(colorName);
    return color.isValid() ? color : QColor(255, 165, 0);
}

int SpectrumWidget::GetTraceOpacity() const {
    // Spectrum trace outline opacity control, 2026-08-15 (user: "along with
    // outline opacity"). Returns value as percentage (1-100).
    QVariant opacityVar = qApp->property("SpectrumTraceOpacity");
    if (opacityVar.isValid()) {
        int opacity = opacityVar.toInt();
        return std::clamp(opacity, 1, 100);
    }
    return 100; // Default to fully opaque
}

} // namespace hl2::gui
