#include "coverage_looks.hpp"

#include <QFontMetricsF>
#include <QPainter>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "hl2/logbook/geo_math.hpp"

using namespace hl2::logbook;

namespace hl2::gui {

namespace {
struct BandRange { const char* name; double lowKhz, highKhz; };
constexpr BandRange kBands[] = {{"160m", 1800, 2000}, {"80m", 3500, 4000}, {"60m", 5300, 5500}, {"40m", 7000, 7300}, {"30m", 10100, 10150}, {"20m", 14000, 14350},
                                {"17m", 18068, 18168}, {"15m", 21000, 21450}, {"12m", 24890, 24990}, {"11m", 26900, 27500}, {"10m", 28000, 29700}, {"6m", 50000, 54000}, {"2m", 144000, 148000}};
int BandIndexOf(double khz) {
    for (int i = 0; i < static_cast<int>(std::size(kBands)); ++i) if (khz >= kBands[i].lowKhz && khz <= kBands[i].highKhz) return i;
    return -1;
}
QColor BandColour(int index) { return QColor::fromHsv((index * 360 / 13 + 200) % 360, 190, 255); }
}  // namespace


std::vector<std::pair<QRectF, int>> PaintCoverageLook(QPainter& painter, const QRectF& area, int look, const std::optional<std::pair<double, double>>& home,
                                                     const std::vector<CoverageWorked>& worked, const std::vector<CoverageSpot>& spots) {
    std::vector<std::pair<QRectF, int>> hits;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    const int w = static_cast<int>(area.width()), h = static_cast<int>(area.height());
    painter.fillRect(area, QColor(14, 15, 19));
    painter.translate(area.topLeft());
    const QColor textColor(235, 240, 248), dim(154, 154, 162);
    const QFont base = painter.font();
    const auto text = [&](const QRectF& box, int flags, const QString& s, const QColor& c, double scale, bool bold = false) {
        QFont f = base;
        f.setPointSizeF(std::max(6.0, base.pointSizeF() * scale));
        f.setBold(bold);
        painter.setFont(f);
        painter.setPen(c);
        painter.drawText(box, flags, QFontMetricsF(f).elidedText(s, Qt::ElideRight, box.width()));
    };
    if (look == 1) {   // reach rings
        if (!home) {
            text(QRectF(12, 12, w - 24, h - 24), Qt::AlignCenter | Qt::TextWordWrap, "Set your location (Settings > Display > Home location) to see stations by bearing and distance.", dim, 1.0);
            painter.restore();
            return hits;
        }
        const QPointF c(w / 2.0, (h - 22) / 2.0);
        const double radius = std::max(40.0, std::min(w, h - 22) / 2.0 - 16.0);
        constexpr double kReach = 20000.0;
        painter.setBrush(Qt::NoBrush);
        for (int km = 5000; km <= 20000; km += 5000) {
            painter.setPen(QPen(QColor(255, 255, 255, 45), 1));
            const double r = radius * km / kReach;
            painter.drawEllipse(c, r, r);
            text(QRectF(c.x() + r * 0.7071 + 2, c.y() + r * 0.7071 - 7, 64, 14), Qt::AlignLeft | Qt::AlignVCenter, QString("%1 km").arg(km), dim, 0.75);
        }
        painter.setPen(QPen(QColor(255, 255, 255, 30), 1));
        painter.drawLine(QPointF(c.x(), c.y() - radius), QPointF(c.x(), c.y() + radius));
        painter.drawLine(QPointF(c.x() - radius, c.y()), QPointF(c.x() + radius, c.y()));
        text(QRectF(c.x() - 10, c.y() - radius - 15, 20, 14), Qt::AlignCenter, "N", dim, 0.8, true);
        const auto place = [&](double lat, double lon) {
            const double km = HaversineKm(home->first, home->second, lat, lon);
            const double bearing = InitialBearingDeg(home->first, home->second, lat, lon) * std::numbers::pi / 180.0;
            const double f = std::min(1.0, km / kReach);
            return QPointF(c.x() + radius * f * std::sin(bearing), c.y() - radius * f * std::cos(bearing));
        };
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(170, 180, 195, 190));
        for (const CoverageWorked& wp : worked) painter.drawEllipse(place(wp.lat, wp.lon), 2.8, 2.8);
        for (size_t i = 0; i < spots.size(); ++i) {
            const CoverageSpot& s = spots[i];
            const QPointF pt = place(s.lat, s.lon);
            const int band = BandIndexOf(s.freqKhz);
            painter.setPen(QPen(QColor(0, 0, 0, 180), 1));
            painter.setBrush(band >= 0 ? BandColour(band) : QColor(200, 200, 200));
            painter.drawEllipse(pt, 5.0, 5.0);
            text(QRectF(pt.x() + 7, pt.y() - 8, 80, 16), Qt::AlignLeft | Qt::AlignVCenter, QString::fromStdString(s.call), textColor, 0.8);
            hits.push_back({QRectF(pt.x() - 8, pt.y() - 8, 16, 16), static_cast<int>(i)});
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(255, 60, 60));
        painter.drawEllipse(c, 6.0, 6.0);
        text(QRectF(8, h - 20, w - 16, 18), Qt::AlignLeft | Qt::AlignVCenter,
             QString("Coloured = live spots (click to tune), grey = worked stations   %1 spots, %2 worked").arg(spots.size()).arg(worked.size()), dim, 0.8);
        painter.restore();
        return hits;
    }
    // spots by band
    constexpr int kRows = static_cast<int>(std::size(kBands));
    std::array<int, kRows> counts{};
    std::array<int, kRows> farthest;
    farthest.fill(-1);
    std::array<double, kRows> farthestKm{};
    for (size_t i = 0; i < spots.size(); ++i) {
        const int band = BandIndexOf(spots[i].freqKhz);
        if (band < 0) continue;
        ++counts[static_cast<size_t>(band)];
        const double km = home ? HaversineKm(home->first, home->second, spots[i].lat, spots[i].lon) : 0.0;
        if (farthest[static_cast<size_t>(band)] < 0 || km > farthestKm[static_cast<size_t>(band)]) { farthest[static_cast<size_t>(band)] = static_cast<int>(i); farthestKm[static_cast<size_t>(band)] = km; }
    }
    const int most = std::max(1, *std::max_element(counts.begin(), counts.end()));
    const double top = 8, bottom = 24;
    const double rowH = std::clamp((h - top - bottom) / kRows, 9.0, 34.0);
    const double scale = std::min(0.9, rowH / 16.0);
    const double labelW = 44, countW = 40;
    const double detailW = std::clamp(w * 0.34, 0.0, 280.0);
    const double barW = std::max(30.0, w - 16 - labelW - countW - detailW);
    for (int b = 0; b < kRows; ++b) {
        const double y = top + b * rowH;
        const bool any = counts[static_cast<size_t>(b)] > 0;
        painter.setPen(Qt::NoPen);
        painter.setBrush(b % 2 ? QColor(24, 24, 28) : QColor(18, 18, 22));
        painter.drawRoundedRect(QRectF(4, y + 1, w - 8, rowH - 2), 4, 4);
        text(QRectF(10, y, labelW, rowH), Qt::AlignLeft | Qt::AlignVCenter, kBands[b].name, any ? textColor : dim, scale, true);
        const QRectF track(10 + labelW, y + rowH * 0.28, barW, rowH * 0.44);
        painter.setBrush(QColor(52, 52, 58));
        painter.drawRoundedRect(track, track.height() / 2, track.height() / 2);
        if (any) {
            painter.setBrush(BandColour(b));
            painter.drawRoundedRect(QRectF(track.left(), track.top(), std::max(track.height(), track.width() * counts[static_cast<size_t>(b)] / most), track.height()), track.height() / 2, track.height() / 2);
        }
        text(QRectF(track.right() + 6, y, countW - 6, rowH), Qt::AlignRight | Qt::AlignVCenter, QString::number(counts[static_cast<size_t>(b)]), any ? textColor : dim, scale, true);
        if (any && farthest[static_cast<size_t>(b)] >= 0 && detailW > 40) {
            const CoverageSpot& s = spots[static_cast<size_t>(farthest[static_cast<size_t>(b)])];
            text(QRectF(track.right() + countW + 4, y, detailW - 8, rowH), Qt::AlignLeft | Qt::AlignVCenter,
                 home ? QString("farthest %1  %2 km").arg(QString::fromStdString(s.call)).arg(std::llround(farthestKm[static_cast<size_t>(b)])) : QString::fromStdString(s.call), dim, scale * 0.95);
        }
    }
    text(QRectF(8, h - 20, w - 16, 18), Qt::AlignLeft | Qt::AlignVCenter, QString("%1 live spots in all").arg(spots.size()), dim, 0.8);
    painter.restore();
    return hits;
}

} // namespace hl2::gui
