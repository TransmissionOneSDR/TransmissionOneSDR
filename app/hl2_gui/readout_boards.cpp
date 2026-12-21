#include "readout_boards.hpp"

#include "look_preview.hpp"

#include <QActionGroup>
#include <QContextMenuEvent>
#include <QFontMetricsF>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <algorithm>
#include <cmath>

namespace hl2::gui {

namespace {
const QColor kBack(14, 15, 19), kCard(24, 24, 28), kEdge(60, 60, 68), kText(240, 240, 240), kDim(154, 154, 162), kGreen(0, 255, 120),
    kAmber(255, 176, 0), kRed(255, 60, 60), kTrack(52, 52, 58);
constexpr double kPi = 3.14159265358979;

void Text(QPainter& p, const QFont& base, const QRectF& box, int flags, const QString& s, const QColor& color, double scale, bool bold = false) {
    QFont f = base;
    f.setPointSizeF(base.pointSizeF() * scale);
    f.setBold(bold);
    p.setFont(f);
    p.setPen(color);
    p.drawText(box, flags, QFontMetricsF(f).elidedText(s, Qt::ElideRight, box.width()));
}
}  // namespace

void LookChoice::Load() { _look = std::clamp(QSettings().value(_key, 0).toInt(), 0, static_cast<int>(_names.size()) - 1); }

bool LookChoice::Set(int look) {
    look = std::clamp(look, 0, static_cast<int>(_names.size()) - 1);
    if (look == _look) return false;
    _look = look;
    QSettings().setValue(_key, look);
    return true;
}

void LookChoice::AddMenu(QMenu& menu, const std::function<void(int)>& chosen) const {
    QMenu* sub = menu.addMenu("Look");
    auto* group = new QActionGroup(sub);
    for (int i = 0; i < _names.size(); ++i) {
        QAction* a = sub->addAction(_names[i], [chosen, i] { chosen(i); });
        a->setCheckable(true);
        a->setChecked(i == _look);
        group->addAction(a);
    }
    AttachLookPreviews(sub, SketchesForNames(_names));
}

// ================================================================ ports

PortBoard::PortBoard(QWidget* parent) : QWidget(parent), _look("antennaSwitchWindow/look", {"Classic buttons", "Port tiles", "Ladder"}) {
    _look.Load();
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumHeight(150);
    setToolTip("<qt>The antenna switch ports, drawn as tiles or a ladder. Click a port to select it, as the buttons do (this moves the real switch, and is locked while transmitting). Right-click a port to rename it. Right-click elsewhere to change the Look.</qt>");
}

void PortBoard::AddLookMenu(QMenu& menu) {
    _look.AddMenu(menu, [this](int i) {
        if (_look.Set(i)) {
            if (lookChanged) lookChanged();
            update();
        }
    });
}

void PortBoard::contextMenuEvent(QContextMenuEvent* event) {
    QMenu menu(this);
    const int hit = HitAt(event->pos());
    if (hit < 0 || !rename) {   // not on a port: the window's own right-click menu (it has the Look entry too)
        event->ignore();
        return;
    }
    menu.addAction("Rename...", [this, hit] { rename(hit); });
    menu.addSeparator();
    AddLookMenu(menu);
    menu.exec(event->globalPos());
}

int PortBoard::HitAt(const QPointF& at) const {
    for (const auto& [r, i] : _hits) if (r.contains(at)) return i;
    return -1;
}

void PortBoard::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    const int hit = HitAt(event->position());
    if (hit >= 0 && clicked) clicked(hit);
}

void PortBoard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), kBack);
    _hits.clear();
    const std::vector<PortTile> ports = source ? source() : std::vector<PortTile>();
    if (ports.empty()) {
        Text(p, font(), rect().adjusted(10, 10, -10, -10), Qt::AlignCenter, "No ports reported yet. Connect the antenna switch.", kDim, 1.0);
        return;
    }
    const int count = static_cast<int>(ports.size());
    if (_look.Get() == 1) {   // tiles
        const int columns = width() >= 420 ? std::min(4, count) : std::min(2, count);
        const int rows = (count + columns - 1) / columns;
        const double gap = 8, w = (width() - gap * (columns + 1)) / columns, h = std::clamp((height() - gap * (rows + 1)) / rows, 70.0, 150.0);
        for (int i = 0; i < count; ++i) {
            const PortTile& t = ports[static_cast<size_t>(i)];
            const QRectF r(gap + (i % columns) * (w + gap), gap + (i / columns) * (h + gap), w, h);
            const QColor edge = t.active ? kGreen : kEdge;
            p.setPen(QPen(edge, t.active ? 2.5 : 1.2));
            p.setBrush(t.active ? QColor(0, 70, 46) : kCard);
            p.drawRoundedRect(r, 10, 10);
            Text(p, font(), QRectF(r.left() + 10, r.top() + 4, 60, h * 0.5), Qt::AlignLeft | Qt::AlignVCenter, QString::number(i + 1), t.active ? kGreen : (t.enabled ? kText : kDim), 2.6, true);
            Text(p, font(), QRectF(r.left() + 62, r.top() + 8, w - 72, h * 0.3), Qt::AlignLeft | Qt::AlignVCenter, t.name, t.enabled ? kText : kDim, 1.0, true);
            Text(p, font(), QRectF(r.left() + 62, r.top() + 8 + h * 0.28, w - 72, h * 0.25), Qt::AlignLeft | Qt::AlignVCenter, t.band, kDim, 0.9);
            Text(p, font(), QRectF(r.left() + 10, r.bottom() - h * 0.3, w - 20, h * 0.26), Qt::AlignLeft | Qt::AlignVCenter, t.active ? (t.frequency.isEmpty() ? "selected" : t.frequency + " MHz") : (t.enabled ? "click to select" : "locked"), t.active ? kGreen : kDim, 0.9);
            _hits.push_back({r, i});
        }
    } else {   // ladder
        const double gap = 6, h = std::clamp((height() - gap * (count + 1)) / count, 34.0, 56.0);
        for (int i = 0; i < count; ++i) {
            const PortTile& t = ports[static_cast<size_t>(i)];
            const QRectF r(8, gap + i * (h + gap), width() - 16, h);
            p.setPen(QPen(t.active ? kGreen : kEdge, t.active ? 2.0 : 1.0));
            p.setBrush(t.active ? QColor(0, 70, 46) : kCard);
            p.drawRoundedRect(r, h / 2, h / 2);
            p.setPen(Qt::NoPen);
            p.setBrush(t.active ? kGreen : QColor(70, 70, 76));
            p.drawEllipse(QPointF(r.left() + h / 2, r.center().y()), h * 0.2, h * 0.2);
            Text(p, font(), QRectF(r.left() + h, r.top(), r.width() * 0.5, h), Qt::AlignLeft | Qt::AlignVCenter, QString("%1  %2").arg(i + 1).arg(t.name), t.enabled ? kText : kDim, 1.05, true);
            Text(p, font(), QRectF(r.left() + r.width() * 0.5, r.top(), r.width() * 0.5 - h * 0.5, h), Qt::AlignRight | Qt::AlignVCenter,
                 t.active && !t.frequency.isEmpty() ? QString("%1  -  %2 MHz").arg(t.band, t.frequency) : t.band, t.active ? kGreen : kDim, 0.95);
            _hits.push_back({r, i});
        }
    }
}

// ================================================================ ATR-1000

AtrBoard::AtrBoard(QWidget* parent) : QWidget(parent), _look("atr1000Window/look", {"Classic meters", "Gauges", "Big readout"}) {
    _look.Load();
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumHeight(170);
    setToolTip("<qt>The tuner's forward power and SWR as gauges or a big readout, with a peak marker. Read-only: use Tune and Abort to work the tuner. Right-click to change the Look.</qt>");
}

void AtrBoard::AddLookMenu(QMenu& menu) {
    _look.AddMenu(menu, [this](int i) {
        if (_look.Set(i)) {
            if (lookChanged) lookChanged();
            update();
        }
    });
}

void AtrBoard::Refresh() {
    const AtrReading r = source ? source() : AtrReading();
    if (r.watts > _peakWatts || r.watts <= 0.5) _peakWatts = r.watts > 0.5 ? r.watts : _peakWatts * 0.995;
    if (r.swr > _peakSwr || r.watts <= 0.5) _peakSwr = r.swr > _peakSwr ? r.swr : std::max(1.0, _peakSwr - 0.002);
    update();
}

void AtrBoard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), kBack);
    const AtrReading r = source ? source() : AtrReading();
    _peakWatts = std::max(_peakWatts, r.watts);   // a repaint only raises the peaks; they fall back in Refresh
    _peakSwr = std::max(_peakSwr, r.swr);
    const double wFrac = std::clamp(r.watts / std::max(1.0, r.wattsMax), 0.0, 1.0);
    const double sFrac = std::clamp((r.swr - 1.0) / std::max(0.1, r.swrMax - 1.0), 0.0, 1.0);
    const QColor swrColor = sFrac >= 0.85 ? kRed : sFrac >= 0.5 ? kAmber : kGreen;
    const QString state = !r.connected ? "not connected" : r.tuning ? "tuning..." : "ready";
    if (_look.Get() == 1) {   // two gauges
        const double half = width() / 2.0;
        const auto gauge = [&](double cx, const QString& label, double frac, const QString& value, const QColor& color, double peakFrac) {
            const double radius = std::min(half * 0.42, height() * 0.55);
            const QPointF pivot(cx, height() * 0.72);
            const QRectF box(pivot.x() - radius, pivot.y() - radius, 2 * radius, 2 * radius);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(kTrack, 11, Qt::SolidLine, Qt::FlatCap));
            p.drawArc(box, 180 * 16, -180 * 16);
            p.setPen(QPen(color, 11, Qt::SolidLine, Qt::FlatCap));
            p.drawArc(box, 180 * 16, static_cast<int>(-180.0 * 16.0 * frac));
            const double peakAngle = (180.0 - 180.0 * std::clamp(peakFrac, 0.0, 1.0)) * kPi / 180.0;
            p.setPen(QPen(kText, 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(pivot.x() + (radius - 10) * std::cos(peakAngle), pivot.y() - (radius - 10) * std::sin(peakAngle)),
                       QPointF(pivot.x() + (radius + 8) * std::cos(peakAngle), pivot.y() - (radius + 8) * std::sin(peakAngle)));
            Text(p, font(), QRectF(cx - radius, pivot.y() - radius * 0.55, 2 * radius, radius * 0.5), Qt::AlignCenter, value, color, 1.9, true);
            Text(p, font(), QRectF(cx - radius, pivot.y() + 6, 2 * radius, 22), Qt::AlignCenter, label, kDim, 1.0);
        };
        gauge(half * 0.5, "Forward power", wFrac, QString("%1 W").arg(r.watts, 0, 'f', 0), kGreen, _peakWatts / std::max(1.0, r.wattsMax));
        gauge(half * 1.5, "SWR", sFrac, QString("%1:1").arg(r.swr, 0, 'f', 2), swrColor, (_peakSwr - 1.0) / std::max(0.1, r.swrMax - 1.0));
        Text(p, font(), QRectF(8, 4, width() - 16, 22), Qt::AlignCenter, state, r.tuning ? kAmber : kDim, 1.0, r.tuning);
    } else {   // big readout
        Text(p, font(), QRectF(10, 6, width() - 20, 22), Qt::AlignLeft | Qt::AlignVCenter, state, r.tuning ? kAmber : kDim, 1.05, true);
        const double colW = (width() - 30) / 2.0;
        const auto column = [&](double x, const QString& label, const QString& value, const QString& peak, double frac, const QColor& color) {
            Text(p, font(), QRectF(x, 30, colW, 20), Qt::AlignLeft | Qt::AlignVCenter, label, kDim, 0.95);
            Text(p, font(), QRectF(x, 48, colW, height() * 0.38), Qt::AlignLeft | Qt::AlignVCenter, value, color, 3.2, true);
            const QRectF bar(x, height() * 0.38 + 56, colW, 12);
            p.setPen(Qt::NoPen);
            p.setBrush(kTrack);
            p.drawRoundedRect(bar, 6, 6);
            p.setBrush(color);
            p.drawRoundedRect(QRectF(bar.left(), bar.top(), std::max(12.0, bar.width() * frac), bar.height()), 6, 6);
            Text(p, font(), QRectF(x, bar.bottom() + 6, colW, 20), Qt::AlignLeft | Qt::AlignVCenter, peak, kDim, 0.9);
        };
        column(10, "Forward power", QString("%1 W").arg(r.watts, 0, 'f', 0), QString("peak %1 W").arg(_peakWatts, 0, 'f', 0), wFrac, kGreen);
        column(20 + colW, "SWR", QString("%1:1").arg(r.swr, 0, 'f', 2), QString("peak %1:1").arg(_peakSwr, 0, 'f', 2), sFrac, swrColor);
    }
}

// ================================================================ stats

ScoreBoard::ScoreBoard(QWidget* parent) : QWidget(parent), _look("statsWindow/look", {"Classic cards", "Scoreboard"}) {
    _look.Load();
    setMinimumHeight(190);
    setToolTip("<qt>The logbook summary as a scoreboard: total QSOs, entities, today, QSL counts, and a ring showing DXCC award progress. Right-click to change the Look.</qt>");
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void ScoreBoard::AddLookMenu(QMenu& menu) {
    _look.AddMenu(menu, [this](int i) {
        if (_look.Set(i)) {
            if (lookChanged) lookChanged();
            update();
        }
    });
}

void ScoreBoard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), kBack);
    const double ringSide = std::min<double>(height() - 16, width() * 0.32);
    const QRectF ring(8, (height() - ringSide) / 2.0, ringSide, ringSide);
    const double frac = _figures.awardTotal > 0 ? std::clamp(static_cast<double>(_figures.awardWorked) / _figures.awardTotal, 0.0, 1.0) : 0.0;
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(kTrack, 14, Qt::SolidLine, Qt::FlatCap));
    p.drawEllipse(ring.adjusted(10, 10, -10, -10));
    p.setPen(QPen(kGreen, 14, Qt::SolidLine, Qt::FlatCap));
    p.drawArc(ring.adjusted(10, 10, -10, -10), 90 * 16, static_cast<int>(-360.0 * 16.0 * frac));
    Text(p, font(), QRectF(ring.left() + 20, ring.center().y() - ringSide * 0.2, ring.width() - 40, ringSide * 0.25), Qt::AlignCenter,
         QString("%1%").arg(std::lround(frac * 100.0)), kGreen, 2.2, true);
    Text(p, font(), QRectF(ring.left() + 20, ring.center().y() + ringSide * 0.04, ring.width() - 40, ringSide * 0.2), Qt::AlignCenter,
         QString("%1 / %2").arg(_figures.awardWorked).arg(_figures.awardTotal), kText, 1.0);
    Text(p, font(), QRectF(ring.left() + 14, ring.bottom() - ringSide * 0.26, ring.width() - 28, ringSide * 0.14), Qt::AlignCenter, _figures.awardTitle, kDim, 0.7);
    const struct Tile { QString label, value; QColor color; } tiles[] = {
        {"Total QSOs", _figures.total, kText}, {_figures.entitiesLabel, _figures.entities, kGreen}, {"Today", _figures.today, kAmber}, {"QSL sent / rcvd", _figures.qsl, kText}};
    const double left = ring.right() + 12, w = (width() - left - 8 - 8) / 2.0, h = (height() - 24) / 2.0;
    for (int i = 0; i < 4; ++i) {
        const QRectF r(left + (i % 2) * (w + 8), 8 + (i / 2) * (h + 8), w, h);
        p.setPen(QPen(kEdge, 1.2));
        p.setBrush(kCard);
        p.drawRoundedRect(r, 10, 10);
        Text(p, font(), QRectF(r.left() + 10, r.top() + 4, r.width() - 20, h * 0.3), Qt::AlignLeft | Qt::AlignVCenter, tiles[i].label, kDim, 0.9);
        double scale = 2.4;   // shrink until the whole figure fits
        for (; scale > 0.9; scale -= 0.1) {
            QFont f = font();
            f.setPointSizeF(font().pointSizeF() * scale);
            f.setBold(true);
            if (QFontMetricsF(f).horizontalAdvance(tiles[i].value) <= r.width() - 20) break;
        }
        Text(p, font(), QRectF(r.left() + 10, r.top() + h * 0.3, r.width() - 20, h * 0.65), Qt::AlignLeft | Qt::AlignVCenter, tiles[i].value, tiles[i].color, scale, true);
    }
}

} // namespace hl2::gui
