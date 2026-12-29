#include "spectrum_data_layer.hpp"

#include <algorithm>
#include <cmath>

#include <QLinearGradient>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>

namespace hl2::gui {

namespace {
inline void HashCombine(size_t& seed, size_t value) { seed ^= value + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2); }
inline void HashStops(size_t& seed, const std::vector<GradientStop>& stops) {
    for (const auto& s : stops) {
        HashCombine(seed, std::hash<double>()(s.offset));
        HashCombine(seed, static_cast<size_t>(s.r) * 65536u + static_cast<size_t>(s.g) * 256u + static_cast<size_t>(s.b));
    }
}
} // namespace

size_t SpectrumDataLayerParams::StyleKey() const {
    size_t seed = 1469598103934665603ULL;
    HashCombine(seed, static_cast<size_t>(widthPx));
    HashCombine(seed, static_cast<size_t>(traceHeightPx));
    HashCombine(seed, static_cast<size_t>(std::lround(dpr * 1000.0)));
    HashCombine(seed, fill ? 1u : 0u);
    HashStops(seed, fillStops);
    HashCombine(seed, traceGradient ? 1u : 0u);
    HashStops(seed, traceStops);
    HashCombine(seed, static_cast<size_t>(traceColor.rgba()));
    HashCombine(seed, std::hash<double>()(lineWidth));
    return seed;
}

// Draws the trace (one y per column, x = column index) as a line `lineWidth` logical pixels thick.
// Perf fix 2026-11-06 (measured with a probe in the running app and reproduced in a stand-alone benchmark): Qt's raster engine strokes a long
// path with a normal pen about 100 to 200 times slower (90 ms a frame at 2512 px wide) whenever the display scale is not 100 percent (125 percent
// here), because the stroker then falls off its fast path. A cosmetic pen of width 1 (one DEVICE pixel) stays on the fast line path at any scale
// (about 2 ms for 2500 points). To reach the wanted thickness the polyline is drawn a few times, each copy shifted by a fraction of a device pixel.
// At exactly 100 percent the original stroked path is kept (it is fast there).
void DrawTraceLine(QPainter& p, const std::vector<float>& ys, double lineWidth, const QColor& color, qreal dpr) {
    if (ys.empty()) return;
    if (qFuzzyCompare(dpr, 1.0)) {
        QPainterPath path;
        for (size_t x = 0; x < ys.size(); ++x) {
            if (x == 0) path.moveTo(0, ys[0]);
            else path.lineTo(static_cast<qreal>(x), ys[x]);
        }
        p.setPen(QPen(color, lineWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        return;
    }
    const double wantedDevicePx = std::max(1.0, lineWidth * dpr);
    const int copies = std::max(1, static_cast<int>(std::ceil(wantedDevicePx - 1e-6)));
    const double spreadDevicePx = wantedDevicePx - 1.0;   // total extra thickness to cover
    QPolygonF poly;
    poly.reserve(static_cast<qsizetype>(ys.size()));
    for (size_t x = 0; x < ys.size(); ++x) poly << QPointF(static_cast<qreal>(x), ys[x]);
    QPen pen(color, 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    pen.setCosmetic(true);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    for (int k = 0; k < copies; ++k) {
        const double offsetDevicePx = (copies > 1 ? spreadDevicePx * k / (copies - 1) : 0.0) - spreadDevicePx * 0.5;   // centred on the true line
        p.save();
        p.translate(0.0, offsetDevicePx / dpr);
        p.drawPolyline(poly);
        p.restore();
    }
}

void PaintDataLayer(QPainter& painter, const SpectrumDataLayerParams& prm, SpectrumDataLayerScratch& s) {
    const int w = prm.widthPx;
    const int traceHeight = prm.traceHeightPx;
    if (w <= 0 || traceHeight <= 0 || prm.lineYs.size() != static_cast<size_t>(w)) return;
    const qreal dpr = prm.dpr;

    if (prm.fill && !prm.fillStops.empty()) {
        // Perf (2026-11-06): the per-column gradient fillRect cost 3 to 6 ms a frame. The fast path writes the same picture into a
        // device-resolution layer row by row (below the highest trace point every row is ONE colour, so a plain fill) and draws it once;
        // measured 2.4x faster at 100 and 125 percent. The only visible difference is that the top edge of the fill is not anti-aliased, and the
        // trace line is drawn over that edge. HL2_LEGACY_SPECTRUM_FILL=1 (read once) brings back the old per-column drawing.
        static const bool legacyFill = qEnvironmentVariableIsSet("HL2_LEGACY_SPECTRUM_FILL");
        if (!legacyFill) {
            const int dw = static_cast<int>(std::ceil(w * dpr));
            const int dh = static_cast<int>(std::ceil(traceHeight * dpr));
            if (dw > 0 && dh > 0) {
                if (s.fillLayer.width() != dw || s.fillLayer.height() != dh || s.fillLayer.devicePixelRatio() != dpr) {
                    s.fillLayer = QImage(dw, dh, QImage::Format_ARGB32_Premultiplied);
                    s.fillLayer.setDevicePixelRatio(dpr);
                }
                // Colour of the fixed gradient at every device row (premultiplied), alpha 110.
                s.fillColumnColors.resize(static_cast<size_t>(dh));
                for (int yd = 0; yd < dh; ++yd) {
                    QColor c = LerpGradientStops(prm.fillStops, (yd + 0.5) / dh);
                    c.setAlpha(110);
                    s.fillColumnColors[static_cast<size_t>(yd)] = qPremultiply(c.rgba());
                }
                s.fillTops.resize(static_cast<size_t>(dw));
                int minTop = dh, maxTop = 0;
                for (int xd = 0; xd < dw; ++xd) {
                    const int x = std::min(w - 1, static_cast<int>(xd / dpr));
                    const int top = std::clamp(static_cast<int>(std::lround(prm.lineYs[static_cast<size_t>(x)] * dpr)), 0, dh);
                    s.fillTops[static_cast<size_t>(xd)] = top;
                    minTop = std::min(minTop, top);
                    maxTop = std::max(maxTop, top);
                }
                for (int yd = minTop; yd < dh; ++yd) {
                    auto* row = reinterpret_cast<QRgb*>(s.fillLayer.scanLine(yd));
                    const QRgb color = s.fillColumnColors[static_cast<size_t>(yd)];
                    if (yd >= maxTop) {
                        std::fill(row, row + dw, color);
                    } else {
                        for (int xd = 0; xd < dw; ++xd) row[xd] = yd >= s.fillTops[static_cast<size_t>(xd)] ? color : 0;
                    }
                }
                if (minTop < dh) painter.drawImage(QPointF(0, minTop / dpr), s.fillLayer, QRectF(0, minTop, dw, dh - minTop));
            }
        } else {
            QLinearGradient fixedGradient(QPointF(0, 0), QPointF(0, std::max(1.0, static_cast<double>(traceHeight))));
            for (const auto& stop : prm.fillStops) {
                QColor c(stop.r, stop.g, stop.b);
                c.setAlpha(110);
                fixedGradient.setColorAt(std::clamp(stop.offset, 0.0, 1.0), c);
            }
            for (int x = 0; x < w; x++) {
                const float y = prm.lineYs[static_cast<size_t>(x)];
                painter.fillRect(QRectF(x, y, 1.0, traceHeight - y), fixedGradient);
            }
        }
    }

    if (prm.traceGradient && !prm.traceStops.empty()) {
        // Trace Color gradient (library): colour the line by height - offset 0 = top of the trace area (peak), 1 = its floor.
        QLinearGradient traceGradient(0.0, 0.0, 0.0, traceHeight);
        for (const auto& stop : prm.traceStops) {
            QColor c(stop.r, stop.g, stop.b);
            c.setAlpha(prm.traceColor.alpha());
            traceGradient.setColorAt(std::clamp(stop.offset, 0.0, 1.0), c);
        }
        // Qt's raster engine strokes a long path with a GRADIENT pen extremely slowly (about 90 ms a frame measured): the line is drawn solid
        // into a transparent layer (a mask) instead, the gradient is applied to it in one SourceIn fill, and the layer is drawn once.
        const QSize layerPx(static_cast<int>(std::ceil(w * dpr)), static_cast<int>(std::ceil((traceHeight + 2 * kDataLayerMargin) * dpr)));
        if (s.traceLayer.size() != layerPx || s.traceLayer.devicePixelRatio() != dpr) {
            s.traceLayer = QImage(layerPx, QImage::Format_ARGB32_Premultiplied);
            s.traceLayer.setDevicePixelRatio(dpr);
        }
        s.traceLayer.fill(Qt::transparent);
        {
            QPainter lp(&s.traceLayer);
            lp.setRenderHint(QPainter::Antialiasing);
            lp.translate(0, kDataLayerMargin);
            DrawTraceLine(lp, prm.lineYs, prm.lineWidth, QColor(0, 0, 0, 255), dpr);
            lp.setCompositionMode(QPainter::CompositionMode_SourceIn);
            lp.fillRect(QRectF(0, -kDataLayerMargin, w, traceHeight + 2 * kDataLayerMargin), traceGradient);
        }
        painter.drawImage(QPointF(0, -kDataLayerMargin), s.traceLayer);
    } else {
        DrawTraceLine(painter, prm.lineYs, prm.lineWidth, prm.traceColor, dpr);
    }

    // Active Peak Hold overlay: drawn AFTER (on top of) the live trace, in a fixed neutral pale colour.
    if (prm.peakYs.size() == static_cast<size_t>(w)) DrawTraceLine(painter, prm.peakYs, 1.0, QColor(255, 255, 255, 160), dpr);
}

void RenderDataLayerImage(const SpectrumDataLayerParams& prm, SpectrumDataLayerScratch& scratch, QImage& out, int& topRowDevice) {
    const qreal dpr = prm.dpr;
    const QSize px(static_cast<int>(std::ceil(prm.widthPx * dpr)), static_cast<int>(std::ceil((prm.traceHeightPx + 2 * kDataLayerMargin) * dpr)));
    if (px.width() <= 0 || px.height() <= 0) { out = QImage(); topRowDevice = 0; return; }
    if (out.size() != px || out.devicePixelRatio() != dpr) {
        out = QImage(px, QImage::Format_ARGB32_Premultiplied);
        out.setDevicePixelRatio(dpr);
    }
    out.fill(Qt::transparent);
    {
        QPainter lp(&out);
        lp.setRenderHint(QPainter::Antialiasing);
        lp.translate(0, kDataLayerMargin);
        PaintDataLayer(lp, prm, scratch);
    }
    float minY = static_cast<float>(prm.traceHeightPx);
    for (float y : prm.lineYs) minY = std::min(minY, y);
    for (float y : prm.peakYs) minY = std::min(minY, y);
    const double topLogical = static_cast<double>(minY) + kDataLayerMargin - prm.lineWidth - 1.0;
    topRowDevice = std::clamp(static_cast<int>(std::floor(topLogical * dpr)), 0, px.height() - 1);
}

} // namespace hl2::gui
