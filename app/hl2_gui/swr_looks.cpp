#include "swr_looks.hpp"

#include "look_preview.hpp"

#include <QActionGroup>
#include <QFontMetricsF>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <algorithm>
#include <cmath>

namespace hl2::gui {

namespace {
const QColor kBack(20, 22, 26), kText(240, 240, 240), kDim(154, 154, 162), kGrid(255, 255, 255, 40);

QColor SwrColor(double swr) {
    if (swr < 1.5) return QColor(46, 204, 113);
    if (swr < 2.0) return QColor(241, 196, 15);
    if (swr < 3.0) return QColor(230, 126, 34);
    return QColor(231, 76, 60);
}

// SWR at a frequency, linearly interpolated between neighbouring points; negative outside the measured range.
double ValueAt(const std::vector<std::pair<double, double>>& pts, double f) {
    if (pts.empty() || f < pts.front().first || f > pts.back().first) return -1.0;
    if (pts.size() == 1) return pts.front().second;
    for (size_t i = 1; i < pts.size(); ++i) {
        if (f <= pts[i].first) {
            const double span = pts[i].first - pts[i - 1].first;
            const double t = span > 0.0 ? (f - pts[i - 1].first) / span : 0.0;
            return pts[i - 1].second + (pts[i].second - pts[i - 1].second) * t;
        }
    }
    return -1.0;
}
}  // namespace

int LoadSwrLook() { return std::clamp(QSettings().value("swrChart/look", 0).toInt(), 0, 2); }
void SaveSwrLook(int look) { QSettings().setValue("swrChart/look", look); }

void AddSwrLookMenu(QMenu& menu, int current, const std::function<void(int)>& chosen) {
    QMenu* sub = menu.addMenu("Chart look");
    auto* group = new QActionGroup(sub);
    const char* names[] = {"Classic line graph", "Colour strip", "Bars"};
    for (int i = 0; i < 3; ++i) {
        QAction* a = sub->addAction(names[i], [chosen, i] { chosen(i); });
        a->setCheckable(true);
        a->setChecked(i == current);
        group->addAction(a);
    }
    AttachLookPreviews(sub, {LookSketch::ChartLine, LookSketch::ChartStrip, LookSketch::ChartBars});
}

void PaintSwrLook(QPainter& p, const QRectF& area, int look, std::vector<std::pair<double, double>> points, double startMhz, double stopMhz,
                  const QString& emptyText, const SwrLookExtras& extras) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(area, kBack);
    std::sort(points.begin(), points.end());
    const QFont base = p.font();
    const auto text = [&](const QRectF& box, int flags, const QString& s, const QColor& color, double scale, bool bold = false) {
        QFont f = base;
        f.setPointSizeF(std::max(6.0, base.pointSizeF() * scale));
        f.setBold(bold);
        p.setFont(f);
        p.setPen(color);
        p.drawText(box, flags, QFontMetricsF(f).elidedText(s, Qt::ElideRight, box.width()));
    };
    if (points.empty() || stopMhz <= startMhz) {
        text(area.adjusted(12, 12, -12, -12), Qt::AlignCenter | Qt::TextWordWrap, emptyText, kDim, 1.0);
        p.restore();
        return;
    }
    const auto best = *std::min_element(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    // the 2:1 window: the run of measurements around the best one that stay at 2:1 or better
    size_t bestIndex = 0;
    for (size_t i = 0; i < points.size(); ++i) if (points[i].first == best.first && points[i].second == best.second) bestIndex = i;
    size_t lo = bestIndex, hi = bestIndex;
    while (lo > 0 && points[lo - 1].second <= 2.0) --lo;
    while (hi + 1 < points.size() && points[hi + 1].second <= 2.0) ++hi;
    const bool hasWindow = best.second <= 2.0;

    const QRectF plot(area.left() + 14, area.top() + 14, area.width() - 28, area.height() - 14 - 28);
    const auto xOf = [&](double mhz) { return plot.left() + (mhz - startMhz) / (stopMhz - startMhz) * plot.width(); };
    const auto axis = [&](double yText) {
        for (int i = 0; i <= 4; ++i) {
            const double mhz = startMhz + (stopMhz - startMhz) * i / 4.0;
            text(QRectF(xOf(mhz) - 40, yText, 80, 16), Qt::AlignHCenter, QString::number(mhz, 'f', 3), kDim, 0.85);
        }
    };

    if (look == 1) {   // colour strip
        const double reserved = extras.drawBelowAxis ? extras.reservedBelowAxis : 0.0;
        const double stripH = std::clamp((plot.height() - reserved) * 0.30, 14.0, 90.0);
        const QRectF strip(plot.left(), plot.top(), plot.width(), stripH);
        for (int x = 0; x < static_cast<int>(strip.width()); ++x) {
            const double mhz = startMhz + (stopMhz - startMhz) * (x + 0.5) / strip.width();
            const double v = ValueAt(points, mhz);
            p.fillRect(QRectF(strip.left() + x, strip.top(), 1.0, strip.height()), v < 0 ? QColor(52, 52, 58) : SwrColor(v));
        }
        p.setPen(QPen(QColor(255, 255, 255, 90), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(strip, 4, 4);
        p.setPen(QPen(kText, 2));   // the best point
        p.drawLine(QPointF(xOf(best.first), strip.top() - 6), QPointF(xOf(best.first), strip.bottom() + 6));
        axis(strip.bottom() + 8);
        if (extras.drawBelowAxis) extras.drawBelowAxis(strip.bottom() + 26);   // right under the frequency labels
        const double top = strip.bottom() + 30 + reserved;
        // The big reading at its full size, and everything else on one line beside it: where the best point is, the colour key, the 2:1 window.
        const QString bigText = QString("%1:1").arg(best.second, 0, 'f', 2);
        text(QRectF(plot.left(), top, plot.width() * 0.4, 40), Qt::AlignLeft | Qt::AlignVCenter, bigText, SwrColor(best.second), 2.8, true);
        const auto widthOf = [&](const QString& s, double scale, bool bold) {
            QFont f = base;
            f.setPointSizeF(std::max(6.0, base.pointSizeF() * scale));
            f.setBold(bold);
            return QFontMetricsF(f).horizontalAdvance(s);
        };
        const double lineY = top + 11.0;   // centred on the big reading
        double lx = plot.left() + widthOf(bigText, 2.8, true) + 24.0;
        const QString bestText = QString("best, at %1 MHz").arg(best.first, 0, 'f', 3);
        const double bestW = widthOf(bestText, 0.95, false) + 6.0;
        text(QRectF(lx, lineY, bestW, 18), Qt::AlignLeft | Qt::AlignVCenter, bestText, kDim, 0.95);
        lx += bestW + 14.0;
        const struct Key { const char* label; double swr; } keys[] = {{"under 1.5", 1.0}, {"under 2", 1.7}, {"under 3", 2.5}, {"3 or more", 4.0}};
        for (const Key& k : keys) {
            p.setPen(Qt::NoPen);
            p.setBrush(SwrColor(k.swr));
            p.drawRoundedRect(QRectF(lx, lineY + 3, 12, 12), 3, 3);
            const double labelW = widthOf(k.label, 0.8, false) + 4.0;
            text(QRectF(lx + 16, lineY, labelW, 18), Qt::AlignLeft | Qt::AlignVCenter, k.label, kDim, 0.8);
            lx += 16.0 + labelW + 10.0;
        }
        const QString windowText = hasWindow ? QString("2:1 window  %1 to %2 MHz  (%3 kHz)").arg(points[lo].first, 0, 'f', 3).arg(points[hi].first, 0, 'f', 3).arg((points[hi].first - points[lo].first) * 1000.0, 0, 'f', 0)
                                              : QString("No point reaches 2:1");
        text(QRectF(lx, lineY - 3, std::max(0.0, plot.right() - lx), 24), Qt::AlignRight | Qt::AlignVCenter, windowText, hasWindow ? QColor(241, 196, 15) : kDim, 1.0, true);
    } else {   // bars
        constexpr double kMax = 6.0;
        const QRectF bars(plot.left() + 30, plot.top(), plot.width() - 30, plot.height() - 18);
        const auto yOf = [&](double swr) { return bars.bottom() - (std::clamp(swr, 1.0, kMax) - 1.0) / (kMax - 1.0) * bars.height(); };
        for (double swr : {1.0, 2.0, 3.0, 6.0}) {
            p.setPen(QPen(swr == 2.0 ? QColor(224, 160, 48, 150) : kGrid, 1, swr == 2.0 ? Qt::DashLine : Qt::SolidLine));
            p.drawLine(QPointF(bars.left(), yOf(swr)), QPointF(bars.right(), yOf(swr)));
            text(QRectF(plot.left(), yOf(swr) - 8, 28, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(swr, 'f', 0), kDim, 0.85);
        }
        const double slot = bars.width() / static_cast<double>(points.size());
        const double barW = std::clamp(slot * 0.78, 2.0, 40.0);
        for (const auto& [mhz, swr] : points) {
            const double cx = bars.left() + (mhz - startMhz) / (stopMhz - startMhz) * bars.width();
            const QRectF bar(cx - barW / 2.0, yOf(swr), barW, bars.bottom() - yOf(swr));
            p.setPen(Qt::NoPen);
            p.setBrush(SwrColor(swr));
            p.drawRoundedRect(bar, std::min(3.0, barW / 2.0), std::min(3.0, barW / 2.0));
            if (mhz == best.first && swr == best.second) {
                p.setPen(QPen(kText, 2));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(bar.adjusted(-1, -1, 1, 1), 3, 3);
            }
        }
        for (int i = 0; i <= 4; ++i) {
            const double mhz = startMhz + (stopMhz - startMhz) * i / 4.0;
            text(QRectF(bars.left() + (mhz - startMhz) / (stopMhz - startMhz) * bars.width() - 40, bars.bottom() + 3, 80, 16), Qt::AlignHCenter, QString::number(mhz, 'f', 3), kDim, 0.85);
        }
        const QString bestText = QString("best %1:1 at %2 MHz").arg(best.second, 0, 'f', 2).arg(best.first, 0, 'f', 3);
        const double pillW = QFontMetricsF(base).horizontalAdvance(bestText) * 1.15 + 16;
        const QRectF pill(bars.center().x() - pillW / 2.0, bars.top() + 4, pillW, 22);
        p.setPen(QPen(QColor(255, 255, 255, 60), 1));
        p.setBrush(QColor(14, 15, 19, 235));
        p.drawRoundedRect(pill, 6, 6);
        text(pill, Qt::AlignCenter, bestText, SwrColor(best.second), 1.0, true);
    }
    p.restore();
}

} // namespace hl2::gui
