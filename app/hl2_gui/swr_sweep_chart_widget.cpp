#include "swr_sweep_chart_widget.hpp"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <algorithm>
#include <cmath>
#include <optional>

#include "hl2/antenna/wire_antenna.hpp"
#include "hl2/protocol/swr_trip_monitor.hpp"
#include "swr_looks.hpp"
#include "swr_mode_strip.hpp"
#include "theme.hpp"
#include <QMenu>
#include <QApplication>
#include <QSettings>

namespace hl2::gui {

SwrSweepChartWidget::SwrSweepChartWidget(QWidget* parent) : QWidget(parent) {
    setStyleSheet("background-color: #1a1a1e; border: 1px solid #26282d;");
    setMouseTracking(true);
    // A right-click here unpins the marker; with nothing pinned it is passed on, so the window's own right-click menu (Chart look) opens.
    _look = LoadSwrLook();
    setToolTip("<qt>SWR against frequency. Shaded areas are outside the bands. Right-click the window for Chart look: the classic line graph (hover for a reading, click to pin one and tune RX1 there), a colour strip of the band, or bars. The same choice is used by the Antenna Designer's chart. Under the graph a strip shows the band plan (CW, data, SSB, FM) and the FT8, FT4 and WSPR frequencies; right-click to turn it off.</qt>");
}

void SwrSweepChartWidget::SetLook(int look) {
    _look = std::clamp(look, 0, 2);
    SaveSwrLook(_look);
    update();
}

void SwrSweepChartWidget::AddLookMenu(QMenu& menu) {
    AddSwrLookMenu(menu, _look, [this](int i) { SetLook(i); });
    QAction* strip = menu.addAction("Band plan under the chart");
    strip->setCheckable(true);
    strip->setChecked(BandStripOn());
    menu.setToolTipsVisible(true);
    strip->setToolTip("Shows the band plan (CW, data, SSB, FM) of your region under the chart, and the usual FT8, FT4 and WSPR frequencies, so you can see where the dips fall. "
                      "The region is chosen in Settings > Band Plan.");
    connect(strip, &QAction::toggled, this, [this](bool on) {
        SetBandStripOn(on);
        update();
    });
}

namespace {
// Painted on every mouse move over the graph, so the saved choice is read once and kept; every chart goes through SetBandStripOn.
std::optional<bool>& BandStripChoice() {
    static std::optional<bool> choice;
    return choice;
}
}  // namespace

bool SwrSweepChartWidget::BandStripOn() {
    auto& choice = BandStripChoice();
    if (!choice) choice = QSettings().value("swrChart/bandStrip", true).toBool();
    return *choice;
}
void SwrSweepChartWidget::SetBandStripOn(bool on) {
    BandStripChoice() = on;
    QSettings().setValue("swrChart/bandStrip", on);
}

namespace {
constexpr int kStripHeight = 35;     // a row of plan segments and two rows of digital marks
constexpr int kStripMinChartHeight = 150;
}  // namespace

int SwrSweepChartWidget::StripHeight() const { return BandStripOn() && height() >= kStripMinChartHeight ? kStripHeight : 0; }

// The strip under the graph: the region's band plan in colour, and the digital calling frequencies as ticks with their names. `left` and `right`
// are where the swept range starts and ends across the widget, so everything lines up with the graph above.
void SwrSweepChartWidget::PaintStrip(QPainter& painter, int top, double left, double right) const {
    if (right <= left || _stopMhz <= _startMhz) return;
    const auto xOf = [&](double mhz) { return left + (mhz - _startMhz) / (_stopMhz - _startMhz) * (right - left); };
    painter.save();
    QFont font("Arial", 7);
    painter.setFont(font);
    const QFontMetricsF metrics(font);
    constexpr double kRow = 11.0;
    const auto region = static_cast<BandPlanRegion>(std::clamp(qApp->property("BandPlanRegion").isValid() ? qApp->property("BandPlanRegion").toInt() : 0, 0, 3));
    for (const SwrStripSegment& segment : SwrStripSegments(region, _startMhz, _stopMhz)) {
        const auto rgb = BandSegmentModeColor(segment.mode);
        const QRectF box(xOf(segment.startMhz), top + 1, std::max(1.0, xOf(segment.stopMhz) - xOf(segment.startMhz)), kRow - 2);
        painter.fillRect(box, QColor(rgb[0], rgb[1], rgb[2], 150));
        const QString text = BandSegmentModeLabel(segment.mode);
        if (box.width() >= metrics.horizontalAdvance(text) + 6) {
            painter.setPen(QColor(245, 245, 248));
            painter.drawText(box, Qt::AlignCenter, text);
        }
    }
    double labelEnd[2] = {-1e9, -1e9};   // where the last label of each of the two rows ends
    for (const SwrStripMark& mark : SwrStripMarks(_startMhz, _stopMhz)) {
        const double x = std::clamp(xOf(mark.mhz), left, right);
        const double widthPx = std::max(2.0, mark.widthMhz / (_stopMhz - _startMhz) * (right - left));
        const QString text = mark.label;
        const double textWidth = metrics.horizontalAdvance(text);
        const int row = x - 1 > labelEnd[0] ? 0 : (x - 1 > labelEnd[1] ? 1 : -1);   // the second row takes a label that would run into the first
        painter.fillRect(QRectF(x, top + kRow, widthPx, 3), QColor(255, 205, 70));   // every tick sits under the plan; the label of a crowded one is a row lower
        if (row < 0) continue;
        labelEnd[row] = x + textWidth + 4;
        painter.setPen(QColor(255, 220, 120));
        painter.drawText(QPointF(x, top + kRow + 3 + 9 + 10 * row), text);
    }
    painter.restore();
}

void SwrSweepChartWidget::SetFrequencyRangeMhz(double startMhz, double stopMhz) {
    _startMhz = startMhz;
    _stopMhz = std::max(stopMhz, startMhz + 0.001); // guard against a zero-width axis
    update();
}

void SwrSweepChartWidget::ClearPoints() {
    _points.clear();
    update();
}

void SwrSweepChartWidget::SetMarkerMhz(double mhz) {
    if (std::abs(mhz - _markerMhz) < 1e-7) return;
    _markerMhz = mhz;
    update();
}

void SwrSweepChartWidget::AddPoint(double freqMhz, double swr) {
    // Kept in frequency order: a quick sweep goes back to fill in around the dip.
    _points.insert(std::lower_bound(_points.begin(), _points.end(), std::pair{freqMhz, 0.0}), {freqMhz, swr});
    update();
}

void SwrSweepChartWidget::SetReferenceCurve(std::vector<std::pair<double, double>> points, const QString& label) {
    _reference = std::move(points);
    _referenceLabel = label;
    update();
}

void SwrSweepChartWidget::SetPredictionCurve(std::vector<std::pair<double, double>> points) {
    _prediction = std::move(points);
    update();
}

namespace {
constexpr int kChartMargin = 40;   // keep in step with paintEvent
}

void SwrSweepChartWidget::mouseMoveEvent(QMouseEvent* event) {
    const double x = event->position().x();
    const int w = width();
    if (x < kChartMargin || x > w - kChartMargin || w <= 2 * kChartMargin) {
        _hoverMhz = -1.0;
    } else {
        _hoverMhz = _startMhz + (x - kChartMargin) / (w - 2 * kChartMargin) * (_stopMhz - _startMhz);
    }
    update();
}

void SwrSweepChartWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::RightButton) {
        _rightUnpinned = _pinnedMhz >= 0.0 && _look == 0;
        _pinnedMhz = -1.0;
    } else if (_hoverMhz >= 0.0) {
        _pinnedMhz = _pinnedMhz >= 0.0 && std::abs(_pinnedMhz - _hoverMhz) < (_stopMhz - _startMhz) * 0.01 ? -1.0 : _hoverMhz;
        if (_look == 0 && event->button() == Qt::LeftButton) emit FrequencyClicked(_hoverMhz);
    }
    update();
}

void SwrSweepChartWidget::contextMenuEvent(QContextMenuEvent* event) {
    if (_rightUnpinned) {   // this right-click only removed the pinned reading
        _rightUnpinned = false;
        event->accept();
        return;
    }
    event->ignore();
}

void SwrSweepChartWidget::leaveEvent(QEvent* event) {
    _hoverMhz = -1.0;
    update();
    QWidget::leaveEvent(event);
}

void SwrSweepChartWidget::paintEvent(QPaintEvent* event) {
    QWidget::paintEvent(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    _look = LoadSwrLook();   // another window may have changed the shared look
    const int stripH = StripHeight();
    if (_look != 0) {
        const QString empty = "No sweep yet. Press Sweep to measure the SWR across the band.";
        if (_look == 1 && stripH > 0 && !_points.empty() && _stopMhz > _startMhz) {
            // The colour strip look puts the band plan right under its frequency labels, where it lines up with the colours above.
            SwrLookExtras extras;
            extras.reservedBelowAxis = stripH;
            extras.drawBelowAxis = [&](double y) { PaintStrip(painter, static_cast<int>(std::lround(y)), 14.0, width() - 14.0); };
            PaintSwrLook(painter, QRectF(rect()), _look, _points, _startMhz, _stopMhz, empty, extras);
        } else {
            PaintSwrLook(painter, QRectF(rect()).adjusted(0, 0, 0, -stripH), _look, _points, _startMhz, _stopMhz, empty);
            if (stripH > 0) PaintStrip(painter, height() - stripH, 14.0, width() - 14.0);   // the looks draw their plot 14 px in from each side
        }
        return;
    }
    if (stripH > 0) PaintStrip(painter, height() - stripH, kChartMargin, width() - kChartMargin);

    const int w = width();
    const int h = height() - stripH;
    const int margin = kChartMargin;

    const double minFreq = _startMhz;
    const double maxFreq = _stopMhz;
    // Real TUNE-mode trip threshold (SwrTripMonitor::SwrTripThresholdTun,
    // 6.0) - this sweep runs entirely through the TUNE code path (see
    // MainWindow::AntennaSweepKeyAndMeasure's own remarks), so it's the
    // actual number already protecting every step, not an invented
    // "acceptable SWR" line. Y-axis always covers at least a bit past it so
    // the reference line is visible even on a clean sweep with every point
    // near 1.0.
    const double tripThreshold = hl2::protocol::SwrTripMonitor::SwrTripThresholdTun;
    double maxSwrSeen = 1.0;
    for (const auto& [freq, swr] : _points) maxSwrSeen = std::max(maxSwrSeen, swr);
    const double minSwr = 1.0;
    // Capped so one total-mismatch point (the calculator reports up to 999) cannot flatten the rest of the trace; points above
    // the top are drawn at the top edge.
    const double maxSwr = std::clamp(std::max(tripThreshold + 1.0, maxSwrSeen * 1.15), tripThreshold + 1.0, 25.0);

    auto xForFreq = [&](double freq) {
        return margin + (freq - minFreq) / (maxFreq - minFreq) * (w - 2 * margin);
    };
    auto yForSwr = [&](double swr) {
        swr = std::min(swr, maxSwr);
        return h - margin - (swr - minSwr) / (maxSwr - minSwr) * (h - 2 * margin);
    };

    // Outside the bands is shaded, with each band edge ruled and the band named.
    {
        double covered = minFreq;
        painter.setFont(QFont("Arial", 8));
        auto shade = [&](double from, double to) {
            if (to > from) painter.fillRect(QRectF(QPointF(xForFreq(from), margin), QPointF(xForFreq(to), h - margin)), QColor(231, 76, 60, 30));
        };
        for (const auto& band : hl2::antenna::AmateurBands()) {   // in frequency order
            if (band.stopMhz <= minFreq || band.startMhz >= maxFreq) continue;
            shade(covered, band.startMhz);
            covered = std::max(covered, band.stopMhz);
            painter.setPen(QPen(QColor(120, 170, 255, 130), 1));
            for (double edge : {band.startMhz, band.stopMhz}) {
                if (edge > minFreq && edge < maxFreq) painter.drawLine(QPointF(xForFreq(edge), margin), QPointF(xForFreq(edge), h - margin));
            }
            painter.drawText(QPointF(xForFreq(std::max(minFreq, band.startMhz)) + 3, h - margin - 4), QString(band.name));
        }
        shade(covered, maxFreq);
    }

    // Vertical grid lines - roughly one per 10% of the sweep range.
    painter.setPen(QPen(QColor("#26282d"), 1));
    constexpr int kVerticalDivisions = 10;
    for (int i = 0; i <= kVerticalDivisions; i++) {
        double freq = minFreq + (maxFreq - minFreq) * i / kVerticalDivisions;
        int x = static_cast<int>(xForFreq(freq));
        painter.drawLine(x, margin, x, h - margin);
    }

    // Horizontal grid lines - one per whole SWR value.
    for (int swrLine = 1; swrLine <= static_cast<int>(maxSwr) + 1; swrLine++) {
        int y = static_cast<int>(yForSwr(swrLine));
        painter.setPen(QPen(QColor("#26282d"), 1));
        painter.drawLine(margin, y, w - margin, y);
    }

    // Trip-threshold reference line - dashed, distinct color, labeled.
    {
        QPen tripPen(QColor("#c0392b"), 1, Qt::DashLine);
        painter.setPen(tripPen);
        int y = static_cast<int>(yForSwr(tripThreshold));
        painter.drawLine(margin, y, w - margin, y);
        painter.setPen(QColor("#c0392b"));
        painter.drawText(w - margin - 90, y - 4, 90, 16, Qt::AlignRight, QString("TUNE trip %1:1").arg(tripThreshold, 0, 'f', 1));
    }

    // Value of a (frequency, SWR) list at a frequency, linearly interpolated; negative outside the list's range.
    auto valueAt = [](const std::vector<std::pair<double, double>>& pts, double freq) {
        if (pts.size() < 2 || freq < pts.front().first || freq > pts.back().first) return -1.0;
        for (size_t i = 1; i < pts.size(); i++) {
            if (freq <= pts[i].first) {
                const double span = pts[i].first - pts[i - 1].first;
                const double t = span > 0.0 ? (freq - pts[i - 1].first) / span : 0.0;
                return pts[i - 1].second + (pts[i].second - pts[i - 1].second) * t;
            }
        }
        return -1.0;
    };
    auto drawCurve = [&](const std::vector<std::pair<double, double>>& pts, const QPen& pen) {
        if (pts.size() < 2) return;
        QPainterPath p;
        bool started = false;
        for (const auto& [freq, swr] : pts) {
            if (freq < minFreq || freq > maxFreq) continue;
            const QPointF pt(xForFreq(freq), yForSwr(swr));
            if (!started) { p.moveTo(pt); started = true; } else { p.lineTo(pt); }
        }
        painter.setBrush(Qt::NoBrush);
        painter.setPen(pen);
        painter.drawPath(p);
    };
    drawCurve(_reference, QPen(QColor(120, 170, 255, 200), 2));
    drawCurve(_prediction, QPen(QColor(255, 255, 255, 170), 1.5, Qt::DashLine));

    // Sweep curve + point markers.
    if (_points.size() > 1) {
        QPainterPath path;
        for (size_t i = 0; i < _points.size(); i++) {
            int x = static_cast<int>(xForFreq(_points[i].first));
            int y = static_cast<int>(yForSwr(_points[i].second));
            if (i == 0) path.moveTo(x, y); else path.lineTo(x, y);
        }

        // Gradient fill under the trace (user, 2026-09-21: "a nice gradient fill for the traces"). The gradient runs with the
        // SWR axis - green at 1:1, through yellow and amber, to red at the TUNE trip line - so the fill itself shows how
        // good or bad each part of the band is, and a tall peak reads red at its top. The same gradient colours the curve.
        const double yBase = yForSwr(minSwr);
        const double yTop = yForSwr(maxSwr);
        auto stopAt = [&](double swr) { return std::clamp((yBase - yForSwr(swr)) / std::max(1.0, yBase - yTop), 0.0, 1.0); };
        auto swrGradient = [&](int alpha) {
            QLinearGradient g(0, yBase, 0, yTop);
            g.setColorAt(0.0, QColor(46, 204, 113, alpha));                                   // 1:1  green
            g.setColorAt(stopAt(1.5), QColor(46, 204, 113, alpha));                           // still good
            g.setColorAt(stopAt(2.0), QColor(241, 196, 15, alpha));                           // 2:1  yellow
            g.setColorAt(stopAt(3.0), QColor(230, 126, 34, alpha));                           // 3:1  amber
            g.setColorAt(stopAt(tripThreshold), QColor(231, 76, 60, alpha));                  // trip  red
            g.setColorAt(1.0, QColor(231, 76, 60, alpha));
            return g;
        };
        QPainterPath area = path;
        area.lineTo(path.currentPosition().x(), yBase);
        area.lineTo(xForFreq(_points.front().first), yBase);
        area.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(swrGradient(90));
        painter.drawPath(area);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QBrush(swrGradient(255)), 2));
        painter.drawPath(path);
    }
    if (!_points.empty()) {
        // Best (lowest-SWR) point highlighted distinctly - the single most
        // useful glance-value an antenna analyzer plot gives.
        auto best = std::min_element(_points.begin(), _points.end(),
            [](const auto& a, const auto& b) { return a.second < b.second; });

        painter.setPen(QPen(AccentColorFor(this), 1));
        painter.setBrush(AccentLightColorFor(this));
        for (const auto& [freq, swr] : _points) {
            int x = static_cast<int>(xForFreq(freq));
            int y = static_cast<int>(yForSwr(swr));
            painter.drawEllipse(x - 2, y - 2, 4, 4);
        }
        int bx = static_cast<int>(xForFreq(best->first));
        int by = static_cast<int>(yForSwr(best->second));
        painter.setPen(QPen(QColor("#2ecc71"), 2));
        painter.setBrush(QColor("#2ecc71"));
        painter.drawEllipse(bx - 5, by - 5, 10, 10);

        // Edges of the 2:1 window around the best point, and the best reading written beside its marker.
        std::vector<hl2::antenna::SwrPoint> sorted;
        sorted.reserve(_points.size());
        for (const auto& [freq, swr] : _points) sorted.push_back({freq, swr});
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.frequencyMhz < b.frequencyMhz; });
        const hl2::antenna::SweepSummary summary = hl2::antenna::SummariseSweep(sorted);
        painter.setFont(QFont("Arial", 9));
        if (summary.hasBandwidth) {
            painter.setPen(QPen(QColor(241, 196, 15, 160), 1, Qt::DotLine));
            for (double edge : {summary.lowMhz, summary.highMhz}) {
                const int ex = static_cast<int>(xForFreq(edge));
                painter.drawLine(ex, margin, ex, h - margin);
            }
            painter.setPen(QColor("#f1c40f"));
            painter.drawText(QRectF(margin + 4, margin - 2, 300, 16), Qt::AlignLeft,
                             QString("2:1 window %1 to %2 MHz (%3 kHz)").arg(summary.lowMhz, 0, 'f', 3).arg(summary.highMhz, 0, 'f', 3).arg(summary.bandwidthKhz, 0, 'f', 0));
        }
        painter.setPen(QColor("#2ecc71"));
        const bool labelLeft = bx > w / 2;
        painter.drawText(QRectF(labelLeft ? bx - 140 : bx + 9, std::min(by + 4, h - margin - 18), 132, 16), labelLeft ? Qt::AlignRight : Qt::AlignLeft,
                         QString("%1:1 at %2").arg(best->second, 0, 'f', 2).arg(best->first, 0, 'f', 3));
    }

    if (_markerMhz >= minFreq && _markerMhz <= maxFreq) {
        painter.setPen(QPen(AccentLightColorFor(this), 1.5, Qt::DashDotLine));
        painter.drawLine(QPointF(xForFreq(_markerMhz), margin), QPointF(xForFreq(_markerMhz), h - margin));
        painter.setFont(QFont("Arial", 8));
        painter.drawText(QPointF(xForFreq(_markerMhz) + 3, margin + 32), QString("RX1 %1").arg(_markerMhz, 0, 'f', 3));
    }

    // Reading under the mouse (or pinned by a click; right-click unpins): frequency and the SWR of each curve there.
    for (double mhz : {_pinnedMhz, _hoverMhz}) {
        if (mhz < 0.0) continue;
        const int mx = static_cast<int>(xForFreq(mhz));
        painter.setPen(QPen(QColor(255, 255, 255, mhz == _pinnedMhz ? 200 : 110), 1, mhz == _pinnedMhz ? Qt::SolidLine : Qt::DashLine));
        painter.drawLine(mx, margin, mx, h - margin);
        QStringList lines{QString("%1 MHz").arg(mhz, 0, 'f', 3)};
        const double live = valueAt(_points, mhz);
        if (live > 0.0) lines << QString("This sweep: %1:1").arg(live, 0, 'f', 2);
        const double ref = valueAt(_reference, mhz);
        if (ref > 0.0) lines << QString("%1: %2:1").arg(_referenceLabel.isEmpty() ? QString("Stored") : _referenceLabel).arg(ref, 0, 'f', 2);
        const double pred = valueAt(_prediction, mhz);
        if (pred > 0.0) lines << QString("Designer: %1:1").arg(pred, 0, 'f', 2);
        painter.setFont(QFont("Arial", 9));
        const QFontMetrics fm(painter.font());
        int boxW = 0;
        for (const QString& l : lines) boxW = std::max(boxW, fm.horizontalAdvance(l));
        boxW += 12;
        const int boxH = static_cast<int>(lines.size()) * 15 + 6;
        const int bxPos = mx + 8 + boxW > w - 4 ? mx - 8 - boxW : mx + 8;
        painter.setPen(QPen(QColor("#555555"), 1));
        painter.setBrush(QColor(20, 22, 26, 225));
        painter.drawRect(bxPos, margin + 20, boxW, boxH);
        painter.setPen(QColor("#e8e8e8"));
        for (int i = 0; i < lines.size(); i++) painter.drawText(bxPos + 6, margin + 20 + 3 + (i + 1) * 15 - 3, lines[i]);
    }

    // Axes.
    painter.setPen(QPen(QColor("#888888"), 1));
    painter.drawLine(margin, h - margin, w - margin, h - margin);
    painter.drawLine(margin, margin, margin, h - margin);

    // Frequency labels.
    painter.setPen(QColor("#cccccc"));
    painter.setFont(QFont("Arial", 9));
    for (int i = 0; i <= kVerticalDivisions; i += 2) {
        double freq = minFreq + (maxFreq - minFreq) * i / kVerticalDivisions;
        int x = static_cast<int>(xForFreq(freq));
        painter.drawText(x - 30, h - margin + 6, 60, 18, Qt::AlignCenter, QString::number(freq, 'f', 3));
    }
    // SWR labels.
    for (int swrLine = 1; swrLine <= static_cast<int>(maxSwr) + 1; swrLine++) {
        int y = static_cast<int>(yForSwr(swrLine));
        painter.drawText(2, y - 8, margin - 6, 16, Qt::AlignRight | Qt::AlignVCenter, QString::number(swrLine));
    }

    // Legend for the extra curves.
    if (!_reference.empty() || !_prediction.empty()) {
        painter.setFont(QFont("Arial", 8));
        const int lx = w - margin - 4;
        if (!_prediction.empty()) {
            painter.setPen(QColor(255, 255, 255, 190));
            painter.drawText(QRectF(lx - 160, margin + 2, 160, 14), Qt::AlignRight, "- - Designer prediction");
        }
        if (!_reference.empty()) {
            painter.setPen(QColor(120, 170, 255));
            painter.drawText(QRectF(lx - 220, margin + 16, 220, 14), Qt::AlignRight,
                             QString("--- %1").arg(_referenceLabel.isEmpty() ? QString("Stored sweep") : _referenceLabel));
        }
    }

    // Axis titles.
    painter.setPen(QColor("#dddddd"));
    painter.setFont(QFont("Arial", 10, QFont::Bold));
    painter.drawText(margin, h - 18, w - 2 * margin, 16, Qt::AlignCenter, "Frequency (MHz)");
    painter.save();
    painter.translate(12, margin + (h - 2 * margin) / 2);
    painter.rotate(-90);
    painter.drawText(-40, -10, 80, 20, Qt::AlignCenter, "SWR");
    painter.restore();
}

} // namespace hl2::gui
