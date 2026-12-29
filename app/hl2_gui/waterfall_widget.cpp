#include "waterfall_widget.hpp"
#include "scale_drag.hpp"
#include <QMouseEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include <QApplication>
#include <QPainter>
#include <QVariant>

#include "custom_gradient.hpp"
#include <QWheelEvent>

namespace {
// Standard SDR heat-map gradient (black -> blue -> cyan -> green ->
// yellow -> red -> white) - see WaterfallWidget's own header remarks for
// why this isn't pixel-matched to a specific reference app's palette.
// Floor color user-customizable, 2026-08-21 (real reference Waterfall field
// "Low Color", Display > RX1/RX2/TX) - was a hardcoded {0,0,0}; the
// bottom stop now reads a live qApp property (same pattern as
// SpectrumWidget's own NoiseFloorLineColor/SpectrumTraceCustomColor),
// defaulting to the original black so existing installs don't change
// look until the user actually picks something in Settings > Display.
struct GradientStop {
    float pos;
    int r, g, b;
};

QColor InterpolateStops(float t, const GradientStop* stops, int count) {
    for (int i = 0; i < count - 1; i++) {
        if (t >= stops[i].pos && t <= stops[i + 1].pos) {
            float span = stops[i + 1].pos - stops[i].pos;
            float frac = span > 0.0f ? (t - stops[i].pos) / span : 0.0f;
            int r = static_cast<int>(stops[i].r + frac * (stops[i + 1].r - stops[i].r));
            int g = static_cast<int>(stops[i].g + frac * (stops[i + 1].g - stops[i].g));
            int b = static_cast<int>(stops[i].b + frac * (stops[i + 1].b - stops[i].b));
            return QColor(r, g, b);
        }
    }
    return QColor(stops[count - 1].r, stops[count - 1].g, stops[count - 1].b);
}

constexpr int kPaletteLutSize = 1024;

// Real perf fix, 2026-09-10 (user asked about performance on lower-end/
// integrated-GPU machines, e.g. a Minisforum UM690 - Ryzen 9 6900HX/Radeon
// 680M, 8GB shared) - the old per-pixel DbToColor did a qApp->property()
// lookup PLUS a QColor(QString) hex-string parse for EVERY pixel, every
// row (PushRow, ~60fps) or every pixel across all 200 history rows
// (RecolorAllRows, on every manual level/AGC-offset change). Hundreds of
// thousands of property lookups/string parses per second at typical
// spectrum widths - real CPU-side cost that ran unconditionally on every
// install, including the default CPU/QPainter waterfall path everyone
// gets out of the box (GPU acceleration is opt-in elsewhere, unrelated to
// this). Fixed by reading the floor-color property once per call and
// building a small fixed-size LUT, then a plain array index per pixel.
// RX2 own colour tabs, 2026-09-22: reads the Rx2-suffixed property first when `isRx2`, falling back to the shared
// RX1 property when the RX2 one is unset - same "follows RX1 until set" convention as SpectrumWidget::
// Rx2AwareProperty (spectrum_widget.hpp). A free function, not a member (BuildWaterfallPaletteLut isn't one either).
QVariant Rx2AwareProperty(bool isRx2, const char* rx1Key, const char* rx2Key) {
    QVariant v;
    if (isRx2) v = qApp->property(rx2Key);
    if (!v.isValid() || (v.typeId() == QMetaType::QString && v.toString().isEmpty())) v = qApp->property(rx1Key);
    return v;
}

std::array<QRgb, kPaletteLutSize> BuildWaterfallPaletteLut(bool isRx2) {
    // A Waterfall Gradient picked from the custom gradient library (Settings > Display) replaces the heat map. Library
    // offsets run 0.0 = loudest .. 1.0 = floor, the opposite of this LUT's t (0 = floor), hence 1 - t. The named
    // built-in presets there keep the heat map below, exactly as before.
    const QString customId = Rx2AwareProperty(isRx2, "WaterfallGradientSelectedId", "WaterfallGradientSelectedIdRx2").toString();
    if (!customId.isEmpty()) {
        if (const auto* custom = hl2::gui::CustomGradientLibrary::Instance().FindById(customId); custom && custom->stops.size() >= 2) {
            auto sorted = custom->stops;
            std::sort(sorted.begin(), sorted.end(), [](const hl2::gui::GradientStop& a, const hl2::gui::GradientStop& b) { return a.offset < b.offset; });
            std::array<QRgb, kPaletteLutSize> customLut{};
            for (int i = 0; i < kPaletteLutSize; i++) {
                const double t = static_cast<double>(i) / static_cast<double>(kPaletteLutSize - 1);
                customLut[static_cast<size_t>(i)] = hl2::gui::LerpGradientStops(sorted, 1.0 - t).rgb();
            }
            return customLut;
        }
    }
    QVariant floorColorVar = Rx2AwareProperty(isRx2, "WaterfallFloorColor", "WaterfallFloorColorRx2");
    QColor floorColor = floorColorVar.isValid() ? QColor(floorColorVar.toString()) : QColor(0, 0, 0);
    if (!floorColor.isValid()) floorColor = QColor(0, 0, 0);
    const GradientStop kStops[] = {
        {0.00f, floorColor.red(), floorColor.green(), floorColor.blue()},
        {0.20f, 0, 0, 180},
        {0.40f, 0, 200, 200},
        {0.60f, 0, 220, 0},
        {0.80f, 220, 220, 0},
        {0.92f, 220, 0, 0},
        {1.00f, 255, 255, 255},
    };
    constexpr int n = sizeof(kStops) / sizeof(kStops[0]);
    std::array<QRgb, kPaletteLutSize> lut{};
    for (int i = 0; i < kPaletteLutSize; i++) {
        float t = static_cast<float>(i) / static_cast<float>(kPaletteLutSize - 1);
        lut[static_cast<size_t>(i)] = InterpolateStops(t, kStops, n).rgb();
    }
    return lut;
}

inline QRgb LookupWaterfallColor(float db, float minDb, float maxDb, const std::array<QRgb, kPaletteLutSize>& lut) {
    // A NaN level (or a zero-width colour range) used to turn into a huge palette index and read far outside the table; both now give the floor colour.
    const float span = maxDb - minDb;
    float t = span > 0.0f ? (db - minDb) / span : 0.0f;
    if (!(t >= 0.0f)) t = 0.0f;   // also catches NaN
    t = std::min(t, 1.0f);
    int idx = static_cast<int>(t * static_cast<float>(kPaletteLutSize - 1) + 0.5f);
    return lut[static_cast<size_t>(idx)];
}
} // namespace

namespace hl2::gui {

WaterfallWidget::WaterfallWidget(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(60);
}

void WaterfallWidget::PushRow(const std::vector<float>& pixels) {
    if (pixels.empty()) return;

    int width = static_cast<int>(pixels.size());
    if (_image.isNull() || _image.width() != width) {
        // (Re)size, e.g. on the very first frame or if pixelCount ever
        // changes - starts black (matches the palette's own 0dB-floor
        // color at minDb) rather than uninitialized garbage.
        _image = QImage(width, kHistoryRows, QImage::Format_RGB32);
        _image.fill(Qt::black);
        // Parallel raw-dB buffer - see SetAutoLevelEnabled's own remarks.
        // _lowDb itself (not -infinity/NaN) so a resize mid-session
        // doesn't leave RecolorAllRows painting stale rows as pure black
        // if it runs before every row has been freshly pushed.
        _dbHistory.assign(static_cast<size_t>(width) * static_cast<size_t>(kHistoryRows), _lowDb);
        _head = 0;
    }

    if (_autoLevelEnabled) {
        // ~10th-percentile pixel value as a real-time noise floor
        // estimate - see this method's own header remarks for why this
        // isn't a known-good reference implementation's own exact algorithm, just a reasonable
        // real-time equivalent. A full sort is fine at real pixel counts
        // (hundreds, not millions) and this only runs once per waterfall
        // row (~15Hz, matching SpectrumAnalyzer's own real frameRate),
        // not per-sample.
        _sortScratch.assign(pixels.begin(), pixels.end());   // reused buffer; only the 10th-percentile element is needed, so no full sort
        const auto nth = _sortScratch.begin() + static_cast<std::ptrdiff_t>(_sortScratch.size() / 10);
        std::nth_element(_sortScratch.begin(), nth, _sortScratch.end());
        float floorEstimate = *nth;
        float targetLow = floorEstimate + _agcOffsetDb;
        // A NaN/inf row would poison the smoothed level for good (every later row would be the floor colour), so such a row is skipped.
        if (std::isfinite(targetLow) && std::isfinite(_lowDb)) {
            _lowDb = _lowDb * (1.0f - kAutoLevelSmoothingAlpha) + targetLow * kAutoLevelSmoothingAlpha;
            _highDb = _lowDb + kAutoLevelSpanDb;
        } else if (std::isfinite(targetLow)) {
            _lowDb = targetLow;   // recover if the level was already bad
            _highDb = _lowDb + kAutoLevelSpanDb;
        }
    }

    // Scroll existing rows down by one (both _image and its parallel raw-
    // dB history), then paint the new frame into row 0 - a fixed-height
    // rolling history, not an unbounded log. Single memmove each, 2026-09-13
    // perf fix - this used to be a per-scanline loop (199 separate memcpy/
    // std::copy calls), moving the exact same total bytes but paying 199x
    // the call overhead instead of 1x. QImage::Format_RGB32 has no inter-
    // scanline padding (4 bytes/pixel is already 4-byte aligned), so the
    // whole image buffer is one contiguous block and can shift in one call;
    // same for the flat row-major _dbHistory buffer.
    // Ring buffer: step the head back one row and overwrite that (the oldest) row in place; no memmove of the history.
    _head = (_head + kHistoryRows - 1) % kHistoryRows;
    // LUT built once per row (not per pixel, see BuildWaterfallPaletteLut's
    // own remarks) - direct scanline write instead of setPixelColor, both
    // real Qt perf wins for a format we know is RGB32 (see the
    // constructor's own QImage(...) call above).
    const auto& lut = PaletteLut();
    auto* row0 = reinterpret_cast<QRgb*>(_image.scanLine(_head));
    float* dbRow0 = &_dbHistory[static_cast<size_t>(_head) * static_cast<size_t>(width)];
    for (int x = 0; x < width; x++) {
        float db = pixels[static_cast<size_t>(x)];
        dbRow0[x] = db;
        row0[x] = LookupWaterfallColor(db, _lowDb, _highDb, lut);
    }

    update();
}

const std::array<QRgb, 1024>& WaterfallWidget::PaletteLut() {
    // The palette was rebuilt (1024 interpolations, property and string parses) for every row and every recolour. It only depends on a few
    // settings, so keep it and rebuild when they change; the 500 ms refresh also picks up an edited custom gradient with the same id.
    const QString key = Rx2AwareProperty(_isRx2, "WaterfallGradientSelectedId", "WaterfallGradientSelectedIdRx2").toString() + QLatin1Char('|') +
                        Rx2AwareProperty(_isRx2, "WaterfallFloorColor", "WaterfallFloorColorRx2").toString();
    if (key != _lutKey || !_lutAge.isValid() || _lutAge.elapsed() > 500) {
        _lut = BuildWaterfallPaletteLut(_isRx2);
        _lutKey = key;
        _lutAge.restart();
    }
    return _lut;
}

void WaterfallWidget::SetColorLevels(float lowDb, float highDb) {
    _lowDb = lowDb;
    _highDb = highDb;
    RecolorAllRows(); // manual level change - see its own remarks for why this can't just wait for new rows
}

void WaterfallWidget::SetAutoLevelEnabled(bool enabled, float agcOffsetDb) {
    // Real bug fix, 2026-08-21 - see this method's own header remarks. A
    // genuine offset CHANGE (not the many no-op re-calls with the SAME
    // value this gets, e.g. every OnConnected) snaps the color window to
    // its new position immediately (shift both edges by the delta, same
    // span) and repaints the WHOLE waterfall from the raw dB history -
    // instant and global, matching what a slider drag should feel like,
    // instead of only affecting brand-new rows over the next ~1-1.5s via
    // auto-level's own gradual smoothing. Skipped on an enable-transition
    // (false->true) - there's no consistent prior baseline to shift FROM
    // in that case, and PushRow's own first-tick floor estimate handles
    // it naturally from there.
    if (enabled && _autoLevelEnabled && agcOffsetDb != _agcOffsetDb) {
        float delta = agcOffsetDb - _agcOffsetDb;
        _lowDb += delta;
        _highDb += delta;
        RecolorAllRows();
    }
    _autoLevelEnabled = enabled;
    _agcOffsetDb = agcOffsetDb;
}

void WaterfallWidget::RecolorAllRows() {
    // See SetAutoLevelEnabled/SetColorLevels' own remarks for why this
    // exists - repaints EVERY already-scrolled row from its own raw dB
    // value using the CURRENT _lowDb/_highDb, instead of leaving old rows
    // stuck with whatever color window was active when they were first
    // pushed (PushRow's own per-row bake never revisits history).
    if (_image.isNull() || _dbHistory.empty()) return;
    int width = _image.width();
    _lutAge.invalidate();   // a recolour is asked for because a setting changed: always rebuild the palette
    const auto& lut = PaletteLut();
    for (int y = 0; y < kHistoryRows; y++) {
        auto* row = reinterpret_cast<QRgb*>(_image.scanLine(y));
        const float* dbRow = &_dbHistory[static_cast<size_t>(y) * static_cast<size_t>(width)];
        for (int x = 0; x < width; x++) {
            row[x] = LookupWaterfallColor(dbRow[x], _lowDb, _highDb, lut);
        }
    }
    update();
}

void WaterfallWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
    if (_image.isNull()) return;
    // Opacity, 2026-08-21 (real reference Waterfall field "Opacity", Display
    // > RX1/RX2/TX) - live qApp property, same read-a-property pattern as
    // every other GUI Settings control in this file. Applied only to the
    // image draw (not the black background fill just above), so a
    // reduced opacity dims the waterfall toward black rather than toward
    // whatever's behind this widget (there's nothing behind it in this
    // app's own layout, but this is the more sensible behavior either
    // way - matches "opacity" meaning "how much waterfall shows through",
    // not "how transparent this widget's whole area is").
    QVariant opacityVar = qApp->property("WaterfallOpacity");
    int opacityPercent = opacityVar.isValid() ? std::clamp(opacityVar.toInt(), 0, 100) : 100;
    painter.setOpacity(opacityPercent / 100.0);
    // Stretch to the widget's current size - same "no interpolation,
    // simple stretch-to-fit" approach as SpectrumWidget's own line plot.
    // The image is a ring buffer: rows _head..end are the newest (top of the display), rows 0.._head-1 the older ones (below them).
    const int w = _image.width();
    const int newest = kHistoryRows - _head;
    const int splitY = _head == 0 ? height() : static_cast<int>(std::lround(static_cast<double>(height()) * newest / kHistoryRows));
    painter.drawImage(QRect(0, 0, width(), splitY), _image, QRect(0, _head, w, newest));
    if (_head > 0) painter.drawImage(QRect(0, splitY, width(), height() - splitY), _image, QRect(0, 0, w, _head));
    painter.setOpacity(1.0);
}

void WaterfallWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    _pressed = true;
    _scaleDragging = false;
    _pressX = event->pos().x();
    _pressY = event->pos().y();
}

void WaterfallWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!_pressed || !(event->buttons() & Qt::LeftButton)) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    const int dy = event->pos().y() - _pressY;
    if (!_scaleDragging && StartsScaleDrag(event->pos().x() - _pressX, dy)) {
        _scaleDragging = true;
        setCursor(Qt::SizeVerCursor);
        emit ScaleDragged(0, true);
    }
    if (_scaleDragging) emit ScaleDragged(dy, false);
}

void WaterfallWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    if (_scaleDragging) unsetCursor();
    _pressed = false;
    _scaleDragging = false;
}

void WaterfallWidget::wheelEvent(QWheelEvent* event) {
    // Identical step-size/modifier convention to SpectrumWidget::
    // wheelEvent - see that method's own remarks. Deliberately duplicated
    // rather than factored into a shared base/mixin: these are two
    // otherwise-unrelated widgets (line plot vs. scrolling image) and the
    // whole wheel-handling logic is 6 lines - not worth a shared type for.
    int numSteps = static_cast<int>(event->angleDelta().y() / 120.0);
    if (numSteps == 0) return;

    // matches the reference implementation exactly, 2026-08-28 - see SpectrumWidget::
    // wheelEvent's own remarks (no reversal, no Ctrl-coarse, Shift still
    // fine-tunes).
    double stepHz = _baseStepHz;
    if (event->modifiers() & Qt::ShiftModifier) stepHz = _baseStepHz / 10.0;

    emit FrequencyStepRequested(numSteps, stepHz);
    event->accept();
}

} // namespace hl2::gui
