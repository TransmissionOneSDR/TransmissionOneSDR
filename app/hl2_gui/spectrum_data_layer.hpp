#pragma once
// The "data layer" of the CPU spectrum: the gradient fill under the trace, the trace line and the peak-hold line (2026-11-06).
//
// It is drawn by ONE function, PaintDataLayer, which takes everything it needs as plain values (SpectrumDataLayerParams), so it can run
// either directly on the widget's painter (the normal paint) or on a worker thread into a transparent image
// (RenderDataLayerImage) that the GUI thread then only has to blit. Nothing in here touches a widget or a qApp property.
#include <vector>

#include <QColor>
#include <QImage>
#include <QPainter>
#include <QRgb>

#include "custom_gradient.hpp"

namespace hl2::gui {

struct SpectrumDataLayerParams {
    int widthPx = 0;                       // widget width in logical pixels (one trace point per column)
    int traceHeightPx = 0;                 // trace area height in logical pixels (the painter's y = 0 is its top)
    qreal dpr = 1.0;                       // device pixel ratio
    bool fill = false;                     // the gradient fill under the trace (off on a HUD)
    std::vector<GradientStop> fillStops;   // sorted by offset
    std::vector<float> lineYs;             // trace y per column (empty when only the style is wanted)
    bool traceGradient = false;
    std::vector<GradientStop> traceStops;  // used when traceGradient
    QColor traceColor;
    double lineWidth = 1.0;
    std::vector<float> peakYs;             // peak-hold line y per column, empty = none

    /// Hash of everything except the data (lineYs/peakYs): two params with the same key draw with the same look.
    size_t StyleKey() const;
};

/// Reused buffers so a frame does not allocate.
struct SpectrumDataLayerScratch {
    QImage fillLayer;
    QImage traceLayer;
    std::vector<QRgb> fillColumnColors;
    std::vector<int> fillTops;
};

/// Draws a line `lineWidth` logical pixels thick through one y per column (x = column index). Fast at any display scale (see the .cpp).
void DrawTraceLine(QPainter& p, const std::vector<float>& ys, double lineWidth, const QColor& color, qreal dpr);

/// Draws fill, trace and peak-hold on `painter` (whose y = 0 is the top of the trace area).
void PaintDataLayer(QPainter& painter, const SpectrumDataLayerParams& params, SpectrumDataLayerScratch& scratch);

/// Margin (logical pixels) above and below the trace area that the layer image keeps for the line's round ends.
constexpr int kDataLayerMargin = 3;

/// Renders the data layer into a transparent image (device resolution, size widthPx x (traceHeightPx + 2 * margin), image y = margin is the
/// trace area's top). topRowDevice returns the first device row that holds anything, so the GUI thread can blit only the used band.
void RenderDataLayerImage(const SpectrumDataLayerParams& params, SpectrumDataLayerScratch& scratch, QImage& out, int& topRowDevice);

} // namespace hl2::gui
