#pragma once

#include <QColor>
#include <QCoreApplication>
#include <QDateTime>
#include <QFont>
#include <QFontMetrics>
#include <QObject>
#include <QPainter>
#include <QRect>
#include <QString>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace hl2::gui {

/// DX Cluster spot overlay label, 2026-08-27 (user: "option to have live
/// spots on the spectrum display above the signal traces... callsign/
/// flag shown"). Deliberately just a frequency + a pre-built label
/// string - MainWindow resolves each hl2::dxcluster::Spot's callsign
/// into a country (hl2::logbook::LookupCountry), then a flag emoji
/// (hl2::logbook::CountryNameToIso2 + a regional-indicator codepoint
/// pair), before ever building one of these. Neither SpectrumWidget nor
/// OpenGLSpectrumRenderer has any DXCC/country-lookup concept of its
/// own - same "widget only draws what it's given" boundary every other
/// overlay in those two classes already uses. A standalone header (not
/// folded into either renderer's own header) so both can use the exact
/// same type without one pulling in the other's much heavier includes.
struct SpectrumSpot {
    double freqHz = 0.0;
    QString label;
    qint64 newUntilMs = 0;   // the name pulses until this time (milliseconds since 1970); 0 = not new
};

/// A newly arrived spot's name pulses for this long (user, 2026-12-16).
inline constexpr qint64 kNewSpotPulseMs = 10000;
inline constexpr double kNewSpotPulsePeriodMs = 600.0;

/// The colour to draw a name in: the usual one, or while the spot is new the same colour fading down and up again.
inline QColor NewSpotColour(QColor colour, qint64 newUntilMs, qint64 nowMs = QDateTime::currentMSecsSinceEpoch()) {
    if (nowMs >= newUntilMs) return colour;
    const double phase = std::fmod(static_cast<double>(newUntilMs - nowMs), kNewSpotPulsePeriodMs) / kNewSpotPulsePeriodMs;
    colour.setAlpha(static_cast<int>(std::lround(colour.alpha() * (0.6 + 0.4 * std::cos(phase * 6.283185307179586)))));
    return colour;
}

/// Remembers when each spot was first seen, so that only a new one pulses: not one that is only listed again.
class NewSpots {
public:
    static constexpr qint64 kForgetMs = 30 * 60 * 1000;   // gone this long, then spotted again: new again

    /// When the pulse of the spot with this key ends. Call for every spot each time the list is rebuilt.
    qint64 Until(const QString& key, qint64 nowMs) {
        // Now and then drop the long-gone ones, so the list cannot grow for as long as the app runs.
        if (nowMs - _prunedMs > kForgetMs) {
            std::erase_if(_seen, [nowMs](const auto& entry) { return nowMs - entry.second.lastMs > kForgetMs; });
            _prunedMs = nowMs;
        }
        const auto [it, fresh] = _seen.try_emplace(key, Seen{nowMs, nowMs});
        if (!fresh && nowMs - it->second.lastMs > kForgetMs) it->second.firstMs = nowMs;
        it->second.lastMs = nowMs;
        return it->second.firstMs + kNewSpotPulseMs;
    }

private:
    struct Seen {
        qint64 firstMs = 0;
        qint64 lastMs = 0;
    };
    std::map<QString, Seen> _seen;
    qint64 _prunedMs = 0;
};

/// Where one DX spot's label actually landed after ComputeDxSpotLabelLayout
/// below - both the paint code and HitTestDxSpot in each renderer use this
/// so a click always lands on what's actually drawn.
struct DxSpotLabelPlacement {
    double freqHz = 0.0;
    QString label;
    int x = 0;         // tick x position, in pixels
    int textX = 0;      // left edge of the label text
    int textWidth = 0;
    int row = 0;        // stacked label row, 0 = topmost
    // Deepest row reached by this spot's own local stack (2026-08-28,
    // user: "no have the lines start below the last listed spot in a
    // row") - the tick line starts below THIS depth, not `row`, so it
    // clears every label in its own stack rather than starting right
    // under its own row and running behind/through the ones below it.
    // Equal to `row` for a spot that isn't stacked with anything.
    int tickStartRow = 0;
    qint64 newUntilMs = 0;   // see SpectrumSpot
};

/// Rectangles (in the widget's own coordinates) that VfoOverlayPositioner (vfo_display.cpp) published on a spectrum
/// widget as its "dxKeepClear" property: the frequency readout and signal meter sitting over it.
inline std::vector<QRect> DxKeepClearRects(const QObject* widget) {
    std::vector<QRect> rects;
    for (const QVariant& v : widget->property("dxKeepClear").toList()) rects.push_back(v.toRect());
    return rects;
}

/// What DX spot labels must stay clear of: the above, and the control rows laid over the spectrum ("dxLabelKeepClear",
/// spectrum_rows_overlay.cpp), which hold down the labels but not the trace.
inline std::vector<QRect> DxLabelKeepClearRects(const QObject* widget) {
    std::vector<QRect> rects = DxKeepClearRects(widget);
    for (const QVariant& v : widget->property("dxLabelKeepClear").toList()) rects.push_back(v.toRect());
    return rects;
}

/// Where the grid, the tuning line and the bandwidth bars may start when button rows lie on the spectrum: a little below the
/// last row, in widget pixels (user, 2026-11-27). 0 when no rows are there.
inline constexpr int kBelowRowsGapPx = 10;
inline int RowsBottomPx(const QObject* widget) {
    int top = 0;
    for (const QVariant& v : widget->property("dxLabelKeepClear").toList()) top = std::max(top, v.toRect().bottom() + 1 + kBelowRowsGapPx);
    return top;
}

/// Top of the vertical tuning line, in widget pixels: below the button rows, and below the readout or signal meter when the
/// line would run through one of them, otherwise 0 (full height).
inline int TuneLineTopPx(const QObject* widget, int tuneXPx, int minTopPx = 0) {
    int top = std::max(minTopPx, RowsBottomPx(widget));
    for (const QRect& r : DxKeepClearRects(widget)) {
        if (tuneXPx >= r.left() && tuneXPx <= r.right()) top = std::max(top, r.bottom() + 1);
    }
    return top;
}

/// Where the manual notches may start, in widget pixels: below the button rows, the frequency readout and the signal meter, with one
/// flat top edge like the bandwidth bars (user, 2026-11-28). 0 when nothing is laid over the spectrum.
inline int NotchTopPx(const QObject* widget) {
    int top = RowsBottomPx(widget);
    for (const QRect& r : DxKeepClearRects(widget)) top = std::max(top, r.bottom() + 1);
    return top;
}

/// Per pixel column: the highest the spectrum trace may reach, as a y in widget pixels (0 = no limit). Under the frequency
/// readout and signal meter the trace, its fill and the peak-hold line are held at the bottom of the overlay instead of
/// running up through it. Empty when no overlay is on the widget.
inline std::vector<int> OverlayTopCapsPx(const QObject* widget, int widthPx) {
    std::vector<int> caps;
    const std::vector<QRect> rects = DxKeepClearRects(widget);
    if (rects.empty() || widthPx <= 0) return caps;
    caps.assign(static_cast<size_t>(widthPx), 0);
    for (const QRect& r : rects) {
        for (int x = std::max(0, r.left()); x <= std::min(widthPx - 1, r.right()); ++x) {
            caps[static_cast<size_t>(x)] = std::max(caps[static_cast<size_t>(x)], r.bottom() + 1);
        }
    }
    return caps;
}

/// The same limits as normalised device y for the GPU renderers (+1 = top of the widget, no limit).
inline std::vector<float> OverlayCapsNdc(const QObject* widget, int widthPx, int heightPx) {
    std::vector<float> caps;
    const std::vector<int> px = OverlayTopCapsPx(widget, widthPx);
    if (px.empty() || heightPx <= 0) return caps;
    caps.reserve(px.size());
    // Never below the bottom of the widget: with the spectrum dragged very short the overlay can reach past it.
    for (int p : px) caps.push_back(std::max(-1.0f, 1.0f - 2.0f * static_cast<float>(p) / static_cast<float>(heightPx)));
    return caps;
}

/// One piece of a filter-bandwidth bar: pixel columns [x0, x1) shaded from topPx (widget pixels) down to the bottom.
struct BarSegment {
    int x0 = 0;
    int x1 = 0;
    int topPx = 0;
};

/// Splits the bar covering pixel columns [loPx, hiPx) so nothing is shaded inside the frequency readout or signal meter:
/// the columns under either one start below it, the rest keep their full height.
inline std::vector<BarSegment> SplitBarAroundReadout(const QObject* widget, int loPx, int hiPx, int minTopPx = 0) {
    std::vector<BarSegment> segments;
    if (hiPx <= loPx) return segments;
    // The whole bar starts just below the readout / signal meter (one flat top edge), not only the columns under them.
    // It also starts below the button rows lying on the spectrum, wherever it is across it.
    int top = std::max(minTopPx, RowsBottomPx(widget));
    for (const QRect& r : DxKeepClearRects(widget)) {
        if (r.right() >= loPx && r.left() < hiPx) top = std::max(top, r.bottom() + 1);
    }
    segments.push_back({loPx, hiPx, top});
    return segments;
}

/// Lays out visible DX spot labels left-to-right along the fixed top row,
/// bumping any label that would overlap an already-placed one down to the
/// next row instead of drawing on top of it (2026-08-28 - a busy band was
/// producing overlapping labels once they all moved to one fixed row).
/// Both SpectrumWidget and OpenGLSpectrumRenderer call this for their
/// paint AND their HitTestDxSpot, so a click always agrees with what got
/// drawn.
///
/// `keepClear` (2026-10-16) lists on-spectrum overlays (frequency readout, signal meter), in widget coordinates, that
/// labels must not be drawn under: a label whose text overlaps one horizontally starts on the first row below it.
/// `firstBaselineY` is the baseline of row 0 and `yOffset` any painter translation the rows are drawn under.
inline std::vector<DxSpotLabelPlacement> ComputeDxSpotLabelLayout(
    const std::vector<SpectrumSpot>& spots, double rulerMinHz, double rulerMaxHz,
    int widgetWidth, const QFontMetrics& fm, const std::vector<QRect>& keepClear = {}, int firstBaselineY = 0, int yOffset = 0) {
    std::vector<DxSpotLabelPlacement> placements;
    if (spots.empty() || rulerMaxHz <= rulerMinHz || widgetWidth <= 0) return placements;

    const double visibleSpan = rulerMaxHz - rulerMinHz;
    for (const auto& spot : spots) {
        if (spot.freqHz < rulerMinHz || spot.freqHz > rulerMaxHz) continue;
        double fraction = std::clamp((spot.freqHz - rulerMinHz) / visibleSpan, 0.0, 1.0);
        DxSpotLabelPlacement p;
        p.freqHz = spot.freqHz;
        p.label = spot.label;
        p.newUntilMs = spot.newUntilMs;
        p.x = static_cast<int>(fraction * widgetWidth);
        p.textWidth = fm.horizontalAdvance(spot.label);
        p.textX = std::clamp(p.x - p.textWidth / 2, 0, std::max(0, widgetWidth - p.textWidth));
        placements.push_back(p);
    }

    std::sort(placements.begin(), placements.end(),
              [](const auto& a, const auto& b) { return a.textX < b.textX; });

    constexpr int kLabelGapPx = 4;
    // 2026-08-29 (user: bottom label of a 5-deep cluster was unreadable) -
    // was 4, which meant a 5th spot in one tight stack got force-capped
    // onto the last row and drawn ON TOP of whatever was already there
    // (row height is a couple dozen px, so 8 rows still costs only a
    // small fraction of the widget's vertical space - plenty of headroom
    // before this could ever crowd the trace itself).
    constexpr int kMaxRows = 8;
    std::vector<int> rowRightEdge(kMaxRows, std::numeric_limits<int>::min());
    // Local-stack tracking, 2026-08-28 - see tickStartRow's own remarks
    // above. `rowStackId[r]` is which stack currently "owns" row r's tail
    // (the stack a new label joins when it's forced into that row);
    // `stackMaxRow[id]` is the deepest row that stack has reached so far.
    // A label that lands on row 0 WITHOUT being bumped there (didn't
    // overlap anything) starts a brand-new stack of its own.
    std::vector<int> rowStackId(kMaxRows, -1);
    std::vector<int> stackMaxRow;
    // Real bug fixed 2026-09-06 (user screenshot: a busy 11m CB band - a
    // dense cluster deeper than kMaxRows - showed several labels' opaque
    // backgrounds stacked illegibly on top of each other at the bottom of
    // the list). Same bug class the 2026-08-29 fix above addressed at a
    // shallower depth (kMaxRows was 4 then) - a label that's still
    // colliding after being capped onto the last row used to get force-
    // drawn there ON TOP of whatever was already legible in that row.
    // Rather than raise kMaxRows again and just push the same failure to
    // an even busier band, `placed` only collects labels that actually
    // found room - an omitted label is harmless, an illegibly-overlapping
    // one actively corrupts a DIFFERENT, otherwise-fine label.
    std::vector<DxSpotLabelPlacement> placed;
    placed.reserve(placements.size());
    for (auto& p : placements) {
        int row = 0;
        const int rowStep = fm.height() + 2;
        for (const QRect& clear : keepClear) {
            if (p.textX + p.textWidth < clear.left() || p.textX > clear.right()) continue;
            // First row whose text top (baseline - ascent) is below the overlay, plus a small gap.
            const int needed = clear.bottom() + 3 + fm.ascent() - (yOffset + firstBaselineY);
            row = std::max(row, std::min((needed + rowStep - 1) / rowStep, kMaxRows - 2));
        }
        int joinedStack = -1;
        while (row < kMaxRows - 1 && p.textX < rowRightEdge[static_cast<size_t>(row)] + kLabelGapPx) {
            int owner = rowStackId[static_cast<size_t>(row)];
            if (owner >= 0 && (joinedStack == -1 || owner < joinedStack)) joinedStack = owner;
            row++;
        }
        if (row == kMaxRows - 1 && p.textX < rowRightEdge[static_cast<size_t>(row)] + kLabelGapPx) continue;
        if (joinedStack == -1) {
            joinedStack = static_cast<int>(stackMaxRow.size());
            stackMaxRow.push_back(row);
        } else {
            stackMaxRow[static_cast<size_t>(joinedStack)] = std::max(stackMaxRow[static_cast<size_t>(joinedStack)], row);
        }
        p.row = row;
        rowRightEdge[static_cast<size_t>(row)] = p.textX + p.textWidth;
        rowStackId[static_cast<size_t>(row)] = joinedStack;
        p.tickStartRow = joinedStack; // resolved to the real row below, second pass
        placed.push_back(p);
    }
    for (auto& p : placed) p.tickStartRow = stackMaxRow[static_cast<size_t>(p.tickStartRow)];
    return placed;
}

/// How far down the spectrum the spot names start, in percent of its height (Settings, "DX Spot Height", held on the
/// application as "SpotDropPercent"). 0 = along the top.
inline constexpr int kDefaultSpotDropPercent = 35;
inline int SpotDropPercent() {
    const QCoreApplication* app = QCoreApplication::instance();
    return app ? std::clamp(app->property("SpotDropPercent").toInt(), 0, 60) : 0;
}

/// Settings, "Follow the signal" beside DX Spot Height: each name sits just above its own signal (held on the application
/// as "SpotFollowSignal"). The percentage is then not used.
inline bool SpotFollowSignal() {
    const QCoreApplication* app = QCoreApplication::instance();
    return app && app->property("SpotFollowSignal").toBool();
}

/// A spot's vertical line: dashes of different colours running down to the signal, pulsing brighter and dimmer (user,
/// 2026-12-14). They move with each repaint of the spectrum, by the clock, so the speed does not depend on the frame rate.
inline constexpr int kSpotDashPx = 4;
inline constexpr int kSpotDashGapPx = 3;
inline constexpr double kSpotDashPxPerSec = 20.0;
inline constexpr double kSpotPulseMs = 900.0;
/// The colour of a dash, by its number along the line's travel, so it keeps its colour as it falls.
inline QColor SpotDashColour(qint64 dash, qint64 nowMs) {
    static constexpr QRgb colours[] = {0xff00e5ff, 0xff4dff65, 0xffffe733, 0xffff9a1f, 0xffff4fd8, 0xff8f7bff};
    constexpr qint64 count = static_cast<qint64>(std::size(colours));
    QColor colour = QColor::fromRgb(colours[((dash % count) + count) % count]);
    const double phase = std::fmod(static_cast<double>(nowMs), kSpotPulseMs) / kSpotPulseMs;
    colour.setAlpha(185 + static_cast<int>(std::lround(70.0 * std::sin(phase * 6.283185307179586))));
    return colour;
}
inline void PaintSpotLine(QPainter& painter, int x, int topY, int bottomY, qint64 nowMs = QDateTime::currentMSecsSinceEpoch()) {
    constexpr double period = kSpotDashPx + kSpotDashGapPx;
    const double travelled = static_cast<double>(nowMs) * kSpotDashPxPerSec / 1000.0;
    const qint64 passed = static_cast<qint64>(std::floor(travelled / period));
    const double offset = travelled - static_cast<double>(passed) * period;
    for (int k = -1; topY + offset + k * period < bottomY; ++k) {
        const double from = std::max<double>(topY, topY + offset + k * period);
        const double to = std::min<double>(bottomY, topY + offset + k * period + kSpotDashPx);
        if (to > from) painter.fillRect(QRectF(x, from, 2.0, to - from), SpotDashColour(k - passed, nowMs));
    }
}

/// Baseline of the first row of spot labels, in the painter's coordinates (`yOffset` = how far down the painter is shifted).
/// With button rows on the spectrum every label starts below the last of them (user, 2026-11-27), not only those across them.
inline int SpotFirstBaselinePx(const QObject* widget, const QFontMetrics& fm, int usualBaselineY, int yOffset = 0) {
    const int rowsBottom = RowsBottomPx(widget);
    const int top = rowsBottom > 0 ? std::max(usualBaselineY, rowsBottom + fm.ascent() - yOffset) : usualBaselineY;
    const int percent = SpotDropPercent();
    if (percent == 0 || SpotFollowSignal()) return top;
    // Moved down, but leaving room for a few rows of names above the foot of a short spectrum.
    const int height = widget->property("height").toInt();
    return std::max(top, std::min(top + height * percent / 100, height - 4 * (fm.height() + 2) - yOffset));
}

/// One spot name: the letters only, with nothing painted behind them, so the spectrum shows through.
inline void PaintSpotName(QPainter& painter, const DxSpotLabelPlacement& p, int baselineY) {
    const QPen pen = painter.pen();
    painter.setPen(NewSpotColour(pen.color(), p.newUntilMs));
    painter.drawText(p.textX, baselineY, p.label);
    painter.setPen(pen);
}

/// Where the grid, the tuning line and the bandwidth bars may start under the spot labels: a little below the lowest label
/// showing, in widget pixels. 0 when no spot is in view. `firstBaselineY` is SpotFirstBaselinePx's answer.
inline int SpotsBottomPx(const QObject* widget, const std::vector<SpectrumSpot>& spots, double rulerMinHz, double rulerMaxHz,
                         int widgetWidth, const QFontMetrics& fm, int firstBaselineY, int yOffset = 0) {
    int bottom = 0;
    if (SpotDropPercent() > 0 || SpotFollowSignal()) return bottom;   // names moved down lie over the grid and bars, which keep their height
    for (const auto& p : ComputeDxSpotLabelLayout(spots, rulerMinHz, rulerMaxHz, widgetWidth, fm, DxLabelKeepClearRects(widget),
                                                  firstBaselineY, yOffset)) {
        bottom = std::max(bottom, yOffset + firstBaselineY + p.row * (fm.height() + 2) + fm.descent() + kBelowRowsGapPx);
    }
    return bottom;
}

/// The highest the trace (or the peak-hold line, when `peaks` is given) reaches in a pixel column, as a y in widget pixels;
/// the foot of the spectrum where there is nothing.
inline std::function<int(int)> SpotSignalY(const std::vector<float>& pixels, const std::vector<float>* peaks, int widthPx, int traceHeight,
                                           float minDb, float maxDb, int yOffset = 0) {
    return [&pixels, peaks, widthPx, traceHeight, minDb, maxDb, yOffset](int x) {
        const size_t n = pixels.size();
        float level = minDb;
        if (n > 0 && widthPx > 0) {
            const double perColumn = static_cast<double>(n - 1) / std::max(1, widthPx - 1);
            const size_t lo = std::min(static_cast<size_t>(std::max(0, x) * perColumn), n - 1);
            const size_t hi = std::min(std::max(lo + 1, static_cast<size_t>((std::max(0, x) + 1) * perColumn)), n);
            const bool withPeaks = peaks && peaks->size() == n;
            for (size_t i = lo; i < hi; ++i) {
                if (std::isfinite(pixels[i])) level = std::max(level, pixels[i]);
                if (withPeaks && std::isfinite((*peaks)[i])) level = std::max(level, (*peaks)[i]);
            }
        }
        const float range = std::max(1e-3f, maxDb - minDb);
        return yOffset + static_cast<int>(traceHeight - (std::min(level, maxDb) - minDb) / range * traceHeight);
    };
}

/// A spot name placed by SpotFollower, in widget pixels.
struct FollowedSpot {
    double freqHz = 0.0;
    QString label;
    int x = 0;
    int textX = 0;
    int textWidth = 0;
    int baselineY = 0;
    int lineTopY = 0;   // where its line starts: under the name, and under any name stacked below it
    int signalY = 0;    // where its line ends: the signal at its own frequency
    bool clickable = true;   // DX spots are; decode marks are not
    QColor colour{};         // of the name, for whoever draws it again
    qint64 newUntilMs = 0;   // see SpectrumSpot
};

/// A spectrum that says where it last drew its spot names, so a HUD panel over it can draw them again on top.
class SpotSource {
public:
    explicit SpotSource(const QWidget* widget) : _widget(widget) { All().push_back(this); }
    ~SpotSource() { std::erase(All(), this); }
    SpotSource(const SpotSource&) = delete;
    SpotSource& operator=(const SpotSource&) = delete;

    static std::vector<const SpotSource*>& All() {
        static std::vector<const SpotSource*> all;
        return all;
    }
    [[nodiscard]] const QWidget* SpotWidget() const { return _widget; }
    [[nodiscard]] const std::vector<FollowedSpot>& PaintedSpots() const { return _painted; }   // in the widget's pixels
    [[nodiscard]] const QFont& SpotFont() const { return _font; }

    /// Called at the start of a frame, then once for each list of names drawn in it.
    void ForgetPaintedSpots() { _painted.clear(); }
    void NotePainted(const std::vector<FollowedSpot>& spots, const QColor& colour, const QFont& font) {
        _font = font;
        for (FollowedSpot spot : spots) {
            spot.colour = colour;
            _painted.push_back(spot);
        }
    }

private:
    const QWidget* _widget;
    std::vector<FollowedSpot> _painted;
    QFont _font;
};

/// Places each spot name just above the signal and peak-hold line under it (user, 2026-12-14). A name moves up at once
/// when the signal rises and comes down slowly after it has stayed low, so it does not jitter with the noise. Names
/// never overlap: one that would is moved above the other, or below it when there is no room above.
class SpotFollower {
public:
    static constexpr int kGapPx = 18;           // between the signal and the foot of the name
    static constexpr int kHoldMs = 1500;        // how long a name stays up after its signal drops
    static constexpr double kFallPxPerSec = 40.0;

    /// Starts a frame: forgets the last frame's names, and the heights of spots not seen for a while.
    void BeginFrame(qint64 nowMs) {
        _nowMs = nowMs;
        _placed.clear();
        for (auto it = _held.begin(); it != _held.end();) it = nowMs - it->second.seenMs > 10000 ? _held.erase(it) : std::next(it);
    }

    /// Places one list of names; a later call in the same frame stays clear of the earlier ones. `signalY` answers for a
    /// pixel column, `topBaselineY` is the highest row and `bottomY` the foot of the spectrum.
    std::vector<FollowedSpot> Place(const std::vector<DxSpotLabelPlacement>& labels, const QFontMetrics& fm, int topBaselineY,
                                    int bottomY, const std::vector<QRect>& keepClear, const std::function<int(int)>& signalY,
                                    bool clickable = true) {
        const size_t first = _placed.size();
        const int rowStep = fm.height() + 2;
        for (const DxSpotLabelPlacement& label : labels) {
            int minY = topBaselineY;
            for (const QRect& clear : keepClear) {
                if (label.textX + label.textWidth < clear.left() || label.textX > clear.right()) continue;
                minY = std::max(minY, clear.bottom() + 3 + fm.ascent());
            }
            const int maxY = std::max(minY, bottomY - fm.descent() - 2);
            int highest = bottomY;
            for (int x = label.textX - 2; x <= label.textX + label.textWidth + 2; ++x) highest = std::min(highest, signalY(x));
            const double wanted = std::clamp(highest - fm.descent() - kGapPx, minY, maxY);
            const int base = std::clamp(static_cast<int>(std::lround(Settle(label, wanted))), minY, maxY);

            const auto collider = [&](int baseline) -> const FollowedSpot* {
                for (const FollowedSpot& other : _placed) {
                    if (label.textX < other.textX + other.textWidth + 4 && other.textX < label.textX + label.textWidth + 4 &&
                        std::abs(baseline - other.baselineY) < rowStep) return &other;
                }
                return nullptr;
            };
            int baseline = base;
            while (const FollowedSpot* other = collider(baseline)) baseline = other->baselineY - rowStep;
            if (baseline < minY) {
                baseline = base;
                while (const FollowedSpot* other = collider(baseline)) baseline = other->baselineY + rowStep;
                if (baseline > maxY) continue;   // no room anywhere: left out rather than drawn over another
            }
            _placed.push_back({label.freqHz, label.label, label.x, label.textX, label.textWidth, baseline, 0, signalY(label.x), clickable});
            _placed.back().newUntilMs = label.newUntilMs;
        }
        for (size_t i = first; i < _placed.size(); ++i) {
            FollowedSpot& spot = _placed[i];
            int lowest = spot.baselineY;
            for (const FollowedSpot& other : _placed) {
                if (spot.x >= other.textX && spot.x <= other.textX + other.textWidth) lowest = std::max(lowest, other.baselineY);
            }
            spot.lineTopY = lowest + fm.descent() + 2;
        }
        return {_placed.begin() + static_cast<std::ptrdiff_t>(first), _placed.end()};
    }

    /// The spot under a click, by where it was last drawn: on its name, or on its line.
    [[nodiscard]] std::optional<double> HitTest(const QPoint& pos, const QFontMetrics& fm) const {
        for (const FollowedSpot& spot : _placed) {
            if (!spot.clickable) continue;
            if (QRect(spot.textX, spot.baselineY - fm.ascent(), spot.textWidth, fm.height()).adjusted(-2, -4, 2, 4).contains(pos)) return spot.freqHz;
        }
        for (const FollowedSpot& spot : _placed) {
            if (!spot.clickable || std::abs(pos.x() - spot.x) > 12) continue;
            if (pos.y() >= spot.baselineY - fm.height() - 4 && pos.y() <= std::max(spot.signalY, spot.baselineY) + 4) return spot.freqHz;
        }
        return std::nullopt;
    }

private:
    struct Held {
        double y = 0.0;
        qint64 seenMs = 0;
        qint64 raisedMs = 0;   // last time the signal was up at this height
        bool falling = false;
    };

    double Settle(const DxSpotLabelPlacement& label, double wanted) {
        const auto [it, fresh] = _held.try_emplace({label.freqHz, label.label}, Held{wanted, _nowMs, _nowMs});
        Held& held = it->second;
        if (!fresh) {
            // A few pixels of noise still count as "up"; once a name is coming down it goes all the way to the signal.
            if (wanted <= held.y + (held.falling ? 0.0 : 4.0)) {
                held.y = std::min(held.y, wanted);
                held.raisedMs = _nowMs;
                held.falling = false;
            } else if (_nowMs - held.raisedMs > kHoldMs) {
                held.y = std::min(wanted, held.y + kFallPxPerSec * static_cast<double>(_nowMs - held.seenMs) / 1000.0);
                held.falling = held.y < wanted;
            }
            held.seenMs = _nowMs;
        }
        return held.y;
    }

    std::map<std::pair<double, QString>, Held> _held;
    std::vector<FollowedSpot> _placed;
    qint64 _nowMs = 0;
};

/// Draws a list of placed names: the lines first, then the letters. `yOffset` is the painter's own shift down.
inline void PaintFollowedSpots(QPainter& painter, const std::vector<FollowedSpot>& spots, int yOffset = 0) {
    for (const FollowedSpot& s : spots) {
        if (s.signalY > s.lineTopY) PaintSpotLine(painter, s.x, s.lineTopY - yOffset, s.signalY - yOffset);
    }
    const QPen pen = painter.pen();
    for (const FollowedSpot& s : spots) {
        painter.setPen(NewSpotColour(pen.color(), s.newUntilMs));
        painter.drawText(s.textX, s.baselineY - yOffset, s.label);
    }
    painter.setPen(pen);
}

} // namespace hl2::gui
