#include "tx_looks.hpp"

#include <algorithm>
#include <cmath>

#include <QLinearGradient>
#include <QPainter>

namespace hl2::gui {

namespace {
const QColor kText(235, 244, 255);
const QColor kDim(160, 178, 194);

QFont SmallFont(const QPainter& painter, int px) {
    QFont f = painter.font();
    f.setPixelSize(px);
    f.setBold(true);
    return f;
}

// Text with a dark edge, readable over a see-through HUD.
void Label(QPainter& painter, const QRect& r, int flags, const QString& text, const QColor& color) {
    painter.setPen(QColor(0, 0, 0, 190));
    painter.drawText(r.translated(1, 1), flags, text);
    painter.setPen(color);
    painter.drawText(r, flags, text);
}

QString Magnitude(double hz) {
    return std::abs(hz) >= 1000.0 ? QString::number(hz / 1000.0, 'g', 3) + "k" : QString::number(std::lround(hz));
}
} // namespace

void TxWaterfall::Push(const std::vector<float>& db, float floorDb, float topDb) {
    if (db.empty() || !(topDb > floorDb)) return;
    if (_image.isNull()) {
        _image = QImage(kColumns, kRows, QImage::Format_ARGB32_Premultiplied);
        _image.fill(Qt::transparent);
    }
    _head = (_head + kRows - 1) % kRows;
    auto* row = reinterpret_cast<QRgb*>(_image.scanLine(_head));
    const size_t n = db.size();
    for (int x = 0; x < kColumns; ++x) {
        const size_t from = std::min(n - 1, static_cast<size_t>(x) * n / kColumns);
        const size_t to = std::clamp(static_cast<size_t>(x + 1) * n / kColumns, from + 1, n);
        const float level = *std::max_element(db.begin() + from, db.begin() + to);
        float t = (level - floorDb) / (topDb - floorDb);
        if (!(t > 0.0f)) t = 0.0f;
        t = std::min(t, 1.0f);
        const QColor c = QColor::fromHsvF((1.0f - t) * 0.66f, 1.0f - std::max(0.0f, t - 0.85f) * 4.0f, 1.0f);
        row[x] = qPremultiply(qRgba(c.red(), c.green(), c.blue(), static_cast<int>(std::min(1.0f, t * 2.2f) * 255.0f)));
    }
}

void TxWaterfall::Paint(QPainter& painter, const QRect& area, const QRectF& dataRect) const {
    if (_image.isNull() || area.height() < 2) return;
    painter.save();
    painter.setClipRect(area, Qt::IntersectClip);
    const int newest = kRows - _head;
    const double split = dataRect.top() + dataRect.height() * newest / kRows;
    painter.drawImage(QRectF(dataRect.left(), dataRect.top(), dataRect.width(), split - dataRect.top()), _image,
                      QRectF(0, _head, kColumns, newest));
    if (_head > 0)
        painter.drawImage(QRectF(dataRect.left(), split, dataRect.width(), dataRect.bottom() - split), _image, QRectF(0, 0, kColumns, _head));
    painter.restore();
}

QString TxReadingsText(const TxReadings& r, double widthHz, bool transmitting) {
    QStringList parts{QString("TX %1 Hz").arg(std::lround(widthHz))};
    if (transmitting) {
        parts << QString("Mic %1 dB").arg(std::lround(r.micDb)) << QString("ALC %1 dB").arg(std::lround(r.alcDb))
              << QString("SWR %1").arg(r.swr, 0, 'f', 2);
    }
    if (!r.pureSignal.isEmpty()) parts << (r.pureSignal.startsWith("PureSignal") ? r.pureSignal : "PureSignal " + r.pureSignal);
    return parts.join("    ");
}

void PaintTxReadings(QPainter& painter, const QRect& area, const QString& text) {
    painter.save();
    // The text shrinks to fit a narrow window.
    int px = 13;
    while (px > 7 && QFontMetrics(SmallFont(painter, px)).horizontalAdvance(text) > area.width() - 8) --px;
    painter.setFont(SmallFont(painter, px));
    Label(painter, area, Qt::AlignCenter, text, kText);
    painter.setPen(QColor(255, 255, 255, 40));
    painter.drawLine(area.left(), area.bottom(), area.right(), area.bottom());
    painter.restore();
}

void PaintTxDbScale(QPainter& painter, const QRect& trace, float minDb, float maxDb) {
    if (!(maxDb > minDb) || trace.height() < 40) return;
    painter.save();
    painter.setFont(SmallFont(painter, 11));
    const int step = trace.height() < 110 ? 40 : 20;
    for (int db = static_cast<int>(std::ceil(minDb / step)) * step; db <= maxDb; db += step) {
        const int y = trace.top() + static_cast<int>((maxDb - db) / (maxDb - minDb) * (trace.height() - 1));
        painter.setPen(QColor(255, 255, 255, 30));
        painter.drawLine(trace.left(), y, trace.right(), y);
        const int textY = std::clamp(y - 7, trace.top(), trace.bottom() - 13);
        Label(painter, QRect(trace.right() - 40, textY, 36, 14), Qt::AlignRight | Qt::AlignVCenter, QString::number(db), kDim);
    }
    painter.restore();
}

void PaintTxHzScale(QPainter& painter, const QRect& row, double lo, double hi, int side) {
    const double span = hi - lo;
    if (!(span > 0.0) || row.width() < 40) return;
    painter.save();
    painter.setFont(SmallFont(painter, 11));
    double step = 500.0;
    while (step / span * row.width() < 48.0) step *= 2.0;
    for (double hz = std::ceil(lo / step) * step; hz <= hi; hz += step) {
        const int x = row.left() + static_cast<int>((hz - lo) / span * row.width());
        if (x < row.left() + 18 || x > row.right() - 18) continue;   // no half figures at the ends
        painter.setPen(QColor(255, 255, 255, 90));
        painter.drawLine(x, row.top(), x, row.top() + 4);
        const double shown = side == 0 ? hz : hz * side;
        Label(painter, QRect(x - 24, row.top() + 5, 48, row.height() - 5), Qt::AlignHCenter | Qt::AlignTop, Magnitude(shown), kDim);
    }
    painter.restore();
}

void PaintTxEdgeHandle(QPainter& painter, int x, const QRect& trace) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(0, 0, 0, 160), 1));
    painter.setBrush(QColor(79, 195, 247));
    const int h = std::min(34, trace.height() - 4);
    painter.drawRoundedRect(QRect(x - 5, trace.center().y() - h / 2, 10, h), 4, 4);
    painter.restore();
}

// A bar's colours run over the whole height it could reach, so a short bar shows only the low colours and the colour itself says how high it is.
namespace {
QLinearGradient UpGradient(const QRect& full, const QColor& bottom, const QColor& middle, const QColor& top) {
    QLinearGradient g(0, full.bottom(), 0, full.top());
    g.setColorAt(0.0, bottom);
    g.setColorAt(0.6, middle);
    g.setColorAt(1.0, top);
    return g;
}
}  // namespace

void PaintTxBars(QPainter& painter, const QRect& area, const std::vector<float>& db, double dataLo, double dataHi, double low,
                 double high, const TxTrace& outline, float minDb, float maxDb) {
    const double lo = std::min(low, high), hi = std::max(low, high);
    if (!(hi > lo) || !(maxDb > minDb) || area.width() < 60 || area.height() < 30) return;
    const int side = TxSideOf(low, high);
    const int bars = std::clamp(area.width() / 18, 8, 32);
    const QRect plot = area.adjusted(0, 0, 0, -16);
    const auto yOf = [&](float level) {
        const float t = std::clamp((level - minDb) / (maxDb - minDb), 0.0f, 1.0f);
        return plot.bottom() - static_cast<int>(t * (plot.height() - 1));
    };
    painter.save();
    const QLinearGradient barFill = UpGradient(plot, QColor(20, 92, 120, 230), QColor(40, 200, 140, 235), QColor(196, 240, 110, 240));
    for (int i = 0; i < bars; ++i) {
        // Low audio frequencies on the left, whichever sideband is in use.
        const int index = side < 0 ? bars - 1 - i : i;
        const double from = lo + (hi - lo) * index / bars, to = lo + (hi - lo) * (index + 1) / bars;
        const int x0 = plot.left() + plot.width() * i / bars + 1, x1 = plot.left() + plot.width() * (i + 1) / bars - 1;
        if (!db.empty() && dataHi > dataLo) {
            const double n = static_cast<double>(db.size() - 1);
            const auto a = static_cast<size_t>(std::clamp((from - dataLo) / (dataHi - dataLo), 0.0, 1.0) * n);
            const auto b = static_cast<size_t>(std::clamp((to - dataLo) / (dataHi - dataLo), 0.0, 1.0) * n);
            const float level = *std::max_element(db.begin() + a, db.begin() + std::max(a, b) + 1);
            const int y = yOf(level);
            painter.fillRect(QRect(QPoint(x0, y), QPoint(x1, plot.bottom())), barFill);
        }
        if (!outline.Empty()) {
            std::optional<float> peak;
            for (int k = 0; k <= 6; ++k) {
                const auto level = outline.LevelAt(from + (to - from) * k / 6.0, side);
                if (level && (!peak || *level > *peak)) peak = level;
            }
            if (peak && *peak > minDb) painter.fillRect(x0, yOf(*peak) - 1, x1 - x0 + 1, 3, QColor(255, 190, 70));
        }
    }
    painter.setFont(SmallFont(painter, 11));
    const QRect row(area.left(), plot.bottom() + 1, area.width(), 15);
    const double a = side == 0 ? lo : std::min(std::abs(lo), std::abs(hi));
    const double b = side == 0 ? hi : std::max(std::abs(lo), std::abs(hi));
    Label(painter, row, Qt::AlignLeft, Magnitude(a) + " Hz", kDim);
    Label(painter, row, Qt::AlignHCenter, Magnitude((a + b) / 2.0) + " Hz", kDim);
    Label(painter, row, Qt::AlignRight, Magnitude(b) + " Hz", kDim);
    painter.restore();
}

void PaintTxSideMeters(QPainter& painter, const QRect& area, const TxReadings& r, bool transmitting) {
    if (area.height() < 50) return;
    struct Meter { const char* name; double fraction; QString value; QColor color; };
    const QColor blue(55, 138, 221);
    const Meter meters[] = {
        {"Mic", (r.micDb + 30.0) / 42.0, QString::number(std::lround(r.micDb)), r.micDb > 0.0 ? QColor(235, 90, 70) : blue},
        {"ALC", (r.alcDb + 30.0) / 42.0, QString::number(std::lround(r.alcDb)), r.alcDb > 0.0 ? QColor(235, 90, 70) : blue},
        {"SWR", (r.swr - 1.0) / 2.0, QString::number(r.swr, 'f', 1), r.swr > 2.0 ? QColor(235, 90, 70) : blue},
    };
    painter.save();
    painter.setFont(SmallFont(painter, 11));
    const int cell = area.width() / 3;
    for (int i = 0; i < 3; ++i) {
        const int x = area.left() + cell * i;
        Label(painter, QRect(x, area.top(), cell, 14), Qt::AlignCenter, meters[i].name, kDim);
        const QRect track(x + 6, area.top() + 16, cell - 12, area.height() - 32);
        painter.setPen(QColor(255, 255, 255, 80));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(track);
        if (transmitting) {
            const int h = static_cast<int>(std::clamp(meters[i].fraction, 0.0, 1.0) * (track.height() - 1));
            const bool over = meters[i].color != blue;
            painter.fillRect(track.left() + 1, track.bottom() - h, track.width() - 1, h,
                             over ? UpGradient(track, QColor(120, 30, 30), QColor(235, 90, 70), QColor(255, 176, 120))
                                  : UpGradient(track, QColor(26, 62, 130), QColor(55, 138, 221), QColor(126, 224, 246)));
        }
        Label(painter, QRect(x, track.bottom() + 2, cell, 14), Qt::AlignCenter, transmitting ? meters[i].value : QString("-"), kText);
    }
    painter.restore();
}

} // namespace hl2::gui
