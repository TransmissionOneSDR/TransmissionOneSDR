#include "beacon_map_widget.hpp"
#include "look_preview.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QActionGroup>
#include <QMenu>
#include <QSettings>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QPainter>
#include <QPainterPath>
#include <QFontMetricsF>
#include <QTimer>
#include <algorithm>
#include <cmath>

#include "world_terrain.hpp"
#include "hl2/logbook/geo_math.hpp"
#include "hl2/logbook/heard_report.hpp"
#include "hl2/logbook/map_projection.hpp"
#include "hl2/logbook/world_outline.hpp"

namespace hl2::gui {

namespace {

constexpr double kFreshSeconds = 30 * 60;   // results older than this are drawn faded and still

QColor FrequencyColor(int frequencyIndex) {
    static const QColor colors[5] = {QColor(79, 195, 247), QColor(102, 220, 120), QColor(255, 220, 60), QColor(255, 150, 50), QColor(230, 100, 220)};
    return colors[std::clamp(frequencyIndex, 0, 4)];
}

}  // namespace

BeaconMapWidget::BeaconMapWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(420, 220);
    _terrain = SharedWorldTerrainSmall();
    for (size_t b = 0; b < hl2::beacon::kBeacons.size(); ++b) {
        if (const auto centre = hl2::logbook::MaidenheadCentre(std::string(hl2::beacon::kBeacons[b].grid))) {
            _position[b] = *centre;
            _hasPosition[b] = true;
        }
    }
    _look = std::clamp(QSettings().value("beaconMap/look", 0).toInt(), 0, 2);
    setToolTip("<qt>The beacons you can hear. Right-click the window for Look: the world map with arcs, reach rings (you in the middle, each beacon by bearing and distance) or a beacon board (a grid of every beacon against the five bands).</qt>");
    _timer = new QTimer(this);
    _timer->setInterval(40);   // 25 frames a second while the map is on screen
    connect(_timer, &QTimer::timeout, this, [this] { update(); });
    _clock.start();
}

void BeaconMapWidget::SetHome(std::optional<std::pair<double, double>> home) {
    _home = home;
    update();
}

void BeaconMapWidget::SetHudLook(bool on) {
    _hudLook = on;
    setAttribute(Qt::WA_TranslucentBackground, on);
    setMinimumSize(on ? QSize(80, 60) : QSize(420, 220));
    _background = QPixmap();   // drawn again in the new look
    update();
}

void BeaconMapWidget::SetFrequencyFilter(int frequencyIndex) {
    _filter = frequencyIndex;
    update();
}

void BeaconMapWidget::NoteResult(const hl2::beacon::BeaconResult& result) {
    if (result.beaconIndex < 0 || result.beaconIndex >= 18 || result.frequencyIndex < 0 || result.frequencyIndex >= 5) return;
    State& s = _state[static_cast<size_t>(result.beaconIndex)][static_cast<size_t>(result.frequencyIndex)];
    s.listened = true;
    s.heard = result.heard;
    s.timeUnix = result.timeUnix;
    s.riseDb = result.riseDb;
    update();
}

void BeaconMapWidget::ClampView() {
    _zoom = std::clamp(_zoom, 1.0, 16.0);
    _viewX = std::clamp(_viewX, 0.0, 1.0 - 1.0 / _zoom);
    _viewY = std::clamp(_viewY, 0.0, 1.0 - 1.0 / _zoom);
}

// The wheel zooms around the pointer (the place under it stays under it); a drag pans a zoomed map; a double-click shows the whole world again.
void BeaconMapWidget::wheelEvent(QWheelEvent* event) {
    if (_look != 0) {   // the drawn looks do not zoom
        event->ignore();
        return;
    }
    const double steps = event->angleDelta().y() / 120.0;
    if (steps == 0.0 || width() <= 0 || height() <= 0) {
        event->ignore();
        return;
    }
    const QPointF at = event->position();
    const double worldX = _viewX + (at.x() / width()) / _zoom;   // the world point under the pointer
    const double worldY = _viewY + (at.y() / height()) / _zoom;
    _zoom = std::clamp(_zoom * std::pow(1.25, steps), 1.0, 16.0);
    _viewX = worldX - (at.x() / width()) / _zoom;
    _viewY = worldY - (at.y() / height()) / _zoom;
    ClampView();
    setCursor(_zoom > 1.01 ? Qt::OpenHandCursor : Qt::ArrowCursor);
    update();
    event->accept();
}

void BeaconMapWidget::mousePressEvent(QMouseEvent* event) {
    if (_look != 0) {   // nor pan
        event->ignore();
        return;
    }
    // Only a zoomed map takes the press (to pan it): at zoom 1 the press goes on, so a HUD can still be dragged by its map.
    if (event->button() == Qt::LeftButton && _zoom > 1.01 && !(event->modifiers() & Qt::ControlModifier)) {
        _panning = true;
        _panFrom = event->pos();
        _panStartX = _viewX;
        _panStartY = _viewY;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    event->ignore();
}

void BeaconMapWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!_panning || width() <= 0 || height() <= 0) {
        event->ignore();
        return;
    }
    _viewX = _panStartX - (event->pos().x() - _panFrom.x()) / (width() * _zoom);
    _viewY = _panStartY - (event->pos().y() - _panFrom.y()) / (height() * _zoom);
    ClampView();
    update();
    event->accept();
}

void BeaconMapWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (_panning && event->button() == Qt::LeftButton) {
        _panning = false;
        setCursor(Qt::OpenHandCursor);
        event->accept();
        return;
    }
    event->ignore();
}

void BeaconMapWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    if (_zoom > 1.01 && event->button() == Qt::LeftButton) {
        _zoom = 1.0;
        _viewX = _viewY = 0.0;
        setCursor(Qt::ArrowCursor);
        update();
        event->accept();
        return;
    }
    event->ignore();
}

void BeaconMapWidget::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    _timer->setInterval(_look == 2 ? 1000 : 40);
    _timer->start();
}

void BeaconMapWidget::hideEvent(QHideEvent* event) {
    QWidget::hideEvent(event);
    _timer->stop();
}

void BeaconMapWidget::SetLook(int look) {
    _look = std::clamp(look, 0, 2);
    QSettings().setValue("beaconMap/look", _look);
    _timer->setInterval(_look == 2 ? 1000 : 40);   // the board only changes slowly; the world map and the rings animate
    update();
}

void BeaconMapWidget::AddLookMenu(QMenu& menu) {
    QMenu* sub = menu.addMenu("Map look");
    auto* group = new QActionGroup(sub);
    const char* names[] = {"World map", "Reach rings", "Beacon board"};
    for (int i = 0; i < 3; ++i) {
        QAction* a = sub->addAction(names[i], [this, i] { SetLook(i); });
        a->setCheckable(true);
        a->setChecked(i == _look);
        group->addAction(a);
    }
    AttachLookPreviews(sub, {LookSketch::MapWorld, LookSketch::MapRings, LookSketch::MapBoard});
}

void BeaconMapWidget::PaintAltLook(QPainter& p) {
    const int w = width(), h = height();
    if (!_hudLook) p.fillRect(rect(), QColor(14, 15, 19));
    const QColor textColor(235, 240, 248), dim(154, 154, 162);
    const double now = QDateTime::currentMSecsSinceEpoch() / 1000.0;
    const int slot = hl2::beacon::SlotAt(now);
    const double t = _clock.elapsed() / 1000.0;
    const QFont base = p.font();
    const auto text = [&](const QRectF& box, int flags, const QString& s, const QColor& c, double scale, bool bold = false) {
        QFont f = base;
        f.setPointSizeF(std::max(6.0, base.pointSizeF() * scale));
        f.setBold(bold);
        p.setFont(f);
        p.setPen(c);
        p.drawText(box, flags, QFontMetricsF(f).elidedText(s, Qt::ElideRight, box.width()));
    };
    const auto callOf = [](size_t b) { return QString::fromUtf8(hl2::beacon::kBeacons[b].call.data(), static_cast<int>(hl2::beacon::kBeacons[b].call.size())); };
    // the best-known state of a beacon on one band: 0 not tried, 1 listened and not heard, 2 heard
    const auto stateOf = [&](size_t b, int f) {
        const State& s = _state[b][static_cast<size_t>(f)];
        return s.heard ? 2 : s.listened ? 1 : 0;
    };
    if (_look == 1) {   // reach rings
        if (!_home) {
            text(rect().adjusted(12, 12, -12, -12), Qt::AlignCenter | Qt::TextWordWrap, "Set your location (Settings > Display > Home location) to see the beacons by bearing and distance.", dim, 1.0);
            return;
        }
        const QPointF c(w / 2.0, (h - 22) / 2.0);
        const double radius = std::max(40.0, std::min(w, h - 22) / 2.0 - 16.0);
        constexpr double kReach = 20000.0;
        p.setBrush(Qt::NoBrush);
        for (int km = 5000; km <= 20000; km += 5000) {
            p.setPen(QPen(QColor(255, 255, 255, 45), 1));
            const double r = radius * km / kReach;
            p.drawEllipse(c, r, r);
            text(QRectF(c.x() + r * 0.7071 + 2, c.y() + r * 0.7071 - 7, 64, 14), Qt::AlignLeft | Qt::AlignVCenter, QString("%1 km").arg(km), dim, 0.75);
        }
        p.setPen(QPen(QColor(255, 255, 255, 30), 1));
        p.drawLine(QPointF(c.x(), c.y() - radius), QPointF(c.x(), c.y() + radius));
        p.drawLine(QPointF(c.x() - radius, c.y()), QPointF(c.x() + radius, c.y()));
        text(QRectF(c.x() - 10, c.y() - radius - 15, 20, 14), Qt::AlignCenter, "N", dim, 0.8, true);
        for (size_t b = 0; b < 18; ++b) {
            if (!_hasPosition[b]) continue;
            const double km = hl2::logbook::HaversineKm(_home->first, _home->second, _position[b].first, _position[b].second);
            const double bearing = hl2::logbook::InitialBearingDeg(_home->first, _home->second, _position[b].first, _position[b].second) * 3.14159265358979 / 180.0;
            const QPointF pt(c.x() + radius * std::min(1.0, km / kReach) * std::sin(bearing), c.y() - radius * std::min(1.0, km / kReach) * std::cos(bearing));
            int bestF = -1, bestState = 0;
            double bestAge = 1e9;
            for (int f = 0; f < 5; ++f) {
                if (_filter >= 0 && f != _filter) continue;
                const int st = stateOf(b, f);
                const double age = std::max(0.0, now - _state[b][static_cast<size_t>(f)].timeUnix);
                if (st > bestState || (st == bestState && st == 2 && age < bestAge)) { bestState = st; bestF = f; bestAge = age; }
            }
            QColor fill(120, 130, 145);
            double dot = 4.0;
            if (bestState == 2) { fill = FrequencyColor(bestF); if (bestAge > kFreshSeconds) fill.setAlpha(110); dot = 6.0; }
            else if (bestState == 1) fill = QColor(190, 70, 70);
            p.setPen(QPen(QColor(0, 0, 0, 180), 1));
            p.setBrush(fill);
            p.drawEllipse(pt, dot, dot);
            if (bestState == 2) text(QRectF(pt.x() + 8, pt.y() - 8, 90, 16), Qt::AlignLeft | Qt::AlignVCenter, callOf(b), textColor, 0.85);
            for (int f = 0; f < 5; ++f) {
                if (_filter >= 0 && f != _filter) continue;
                if (static_cast<size_t>(hl2::beacon::BeaconOnAir(f, slot)) != b) continue;
                const double pulse = std::fmod(t * 0.9 + f * 0.2, 1.0);
                QColor ring = FrequencyColor(f);
                ring.setAlpha(static_cast<int>(220 * (1.0 - pulse)));
                p.setPen(QPen(ring, 2));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(pt, 7.0 + pulse * 10.0, 7.0 + pulse * 10.0);
            }
        }
        p.setPen(QPen(Qt::white, 2));
        p.setBrush(QColor(255, 60, 60));
        p.drawEllipse(c, 6.0, 6.0);
        text(QRectF(8, h - 20, w - 16, 18), Qt::AlignLeft | Qt::AlignVCenter, "Each dot is a beacon: colour = band heard on, red = listened, not heard, grey = not tried", dim, 0.8);
        return;
    }
    // beacon board: 18 rows, five band columns
    const double top = 26, bottom = 22;
    const double rowH = std::clamp((h - top - bottom) / 18.0, 8.0, 30.0);
    const double rowScale = std::min(0.85, rowH / 15.0);
    const double callW = std::clamp(w * 0.34, 90.0, 240.0);
    const double colW = std::max(24.0, (w - callW - 16.0) / 5.0);
    for (int f = 0; f < 5; ++f) {
        text(QRectF(8 + callW + f * colW, 4, colW, 20), Qt::AlignCenter, QString::number(hl2::beacon::kFrequenciesHz[static_cast<size_t>(f)] / 1e6, 'f', 3), _filter < 0 || _filter == f ? FrequencyColor(f) : dim, 0.9, true);
    }
    for (size_t b = 0; b < 18; ++b) {
        const double y = top + static_cast<double>(b) * rowH;
        bool onAirNow = false;
        for (int f = 0; f < 5; ++f) if (static_cast<size_t>(hl2::beacon::BeaconOnAir(f, slot)) == b) onAirNow = true;
        p.setPen(Qt::NoPen);
        p.setBrush(onAirNow ? QColor(255, 255, 255, 22) : (b % 2 ? QColor(24, 24, 28) : QColor(18, 18, 22)));
        p.drawRoundedRect(QRectF(4, y + 1, w - 8, rowH - 2), 4, 4);
        text(QRectF(10, y, callW - 6, rowH), Qt::AlignLeft | Qt::AlignVCenter,
             QString("%1  %2").arg(callOf(b), QString::fromUtf8(hl2::beacon::kBeacons[b].place.data(), static_cast<int>(hl2::beacon::kBeacons[b].place.size()))), textColor, rowScale, onAirNow);
        for (int f = 0; f < 5; ++f) {
            const QPointF cc(8 + callW + f * colW + colW / 2.0, y + rowH / 2.0);
            const State& s = _state[b][static_cast<size_t>(f)];
            const double r = std::min(rowH, colW) * 0.3;
            const int st = stateOf(b, f);
            const bool dimmed = _filter >= 0 && f != _filter;
            if (st == 2) {
                QColor fill = FrequencyColor(f);
                if (now - s.timeUnix > kFreshSeconds || dimmed) fill.setAlpha(110);
                p.setPen(Qt::NoPen);
                p.setBrush(fill);
                p.drawEllipse(cc, r, r);
                if (rowH >= 18.0 && colW >= 40.0) text(QRectF(cc.x() + r + 2, y, colW / 2.0, rowH), Qt::AlignLeft | Qt::AlignVCenter, QString("+%1").arg(std::llround(s.riseDb)), textColor, 0.7);
            } else if (st == 1) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(190, 70, 70, dimmed ? 90 : 220));
                p.drawEllipse(cc, r * 0.7, r * 0.7);
            } else {
                p.setPen(QPen(QColor(120, 130, 145, dimmed ? 60 : 140), 1));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(cc, r * 0.6, r * 0.6);
            }
            if (static_cast<size_t>(hl2::beacon::BeaconOnAir(f, slot)) == b) {
                p.setPen(QPen(FrequencyColor(f), 2));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(cc, r + 3.0, r + 3.0);
            }
        }
    }
    text(QRectF(8, h - 20, w - 16, 18), Qt::AlignLeft | Qt::AlignVCenter, "Filled = heard (rise in dB)   red = listened, not heard   ring = on the air now", dim, 0.8);
}

void BeaconMapWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    if (_look != 0) {
        PaintAltLook(p);
        return;
    }
    const int w = width(), h = height();
    const qreal ratio = devicePixelRatioF();   // drawn in screen pixels, so it stays sharp at any Windows scale
    if (_background.size() != size() * ratio || _bgZoom != _zoom || _bgViewX != _viewX || _bgViewY != _viewY) {   // the world picture is scaled once per size and view, not on every animation frame
        QPixmap background(size() * ratio);
        background.setDevicePixelRatio(ratio);
        if (_hudLook) background.fill(Qt::transparent);
        QPainter bp(&background);
        bp.setRenderHint(QPainter::SmoothPixmapTransform, true);
        bp.setRenderHint(QPainter::Antialiasing, true);
        if (!_hudLook) bp.fillRect(rect(), QColor(14, 22, 34));
        if (!_terrain.isNull()) {
            bp.setOpacity(_hudLook ? 0.35 : 0.5);
            const QRectF source(_viewX * _terrain.width(), _viewY * _terrain.height(), _terrain.width() / _zoom, _terrain.height() / _zoom);
            bp.drawImage(QRectF(rect()), _terrain, source);
            bp.setOpacity(1.0);
        } else {
            bp.setPen(QPen(QColor(90, 120, 150), 1));
            for (const auto& polygon : hl2::logbook::WorldOutlinePolygons()) {
                QPolygonF poly;
                for (const auto& pt : polygon) {
                    const auto xy = hl2::logbook::LonLatToPixel(pt.lon, pt.lat, w, h);
                    poly << QPointF((xy.first / w - _viewX) * _zoom * w, (xy.second / h - _viewY) * _zoom * h);
                }
                bp.drawPolyline(poly);
            }
        }
        bp.end();
        _background = background;
        _bgZoom = _zoom;
        _bgViewX = _viewX;
        _bgViewY = _viewY;
    }
    p.drawPixmap(0, 0, _background);
    auto toPoint = [&](double lat, double lon) {
        const auto xy = hl2::logbook::LonLatToPixel(lon, lat, w, h);
        return QPointF((xy.first / w - _viewX) * _zoom * w, (xy.second / h - _viewY) * _zoom * h);
    };

    const double now = QDateTime::currentMSecsSinceEpoch() / 1000.0;
    const double t = _clock.elapsed() / 1000.0;
    const int slot = hl2::beacon::SlotAt(now);

    // what to show for each beacon under the current filter: the newest heard result, else any listened result
    struct Shown { bool listened = false, heard = false; int frequency = 0; double age = 0.0; };
    std::array<Shown, 18> shown{};
    for (size_t b = 0; b < 18; ++b) {
        for (int f = 0; f < 5; ++f) {
            if (_filter >= 0 && f != _filter) continue;
            const State& s = _state[b][static_cast<size_t>(f)];
            if (!s.listened) continue;
            const double age = std::max(0.0, now - s.timeUnix);
            if (s.heard && (!shown[b].heard || age < shown[b].age)) shown[b] = {true, true, f, age};
            else if (!shown[b].listened) shown[b] = {true, false, f, age};
        }
    }

    // beacons on the air right now (one per frequency, or just the filtered one): they get a dim moving arc even before anything is heard
    std::array<int, 18> onAirFrequency;
    onAirFrequency.fill(-1);
    for (int f = 0; f < 5; ++f) {
        if (_filter >= 0 && f != _filter) continue;
        onAirFrequency[static_cast<size_t>(hl2::beacon::BeaconOnAir(f, slot))] = f;
    }

    // arcs and travelling highlights: bright for beacons heard, dim and dashed for a beacon that is on the air but not heard (yet)
    if (_home) {
        for (size_t b = 0; b < 18; ++b) {
            const bool heard = shown[b].heard;
            const int onAir = onAirFrequency[b];
            if (!_hasPosition[b] || (!heard && onAir < 0)) continue;
            const bool fresh = heard ? shown[b].age <= kFreshSeconds : true;
            QColor color = FrequencyColor(heard ? shown[b].frequency : onAir);
            std::array<QPointF, 49> samples;
            for (int i = 0; i <= 48; ++i) {
                const auto mid = hl2::logbook::GreatCircleIntermediatePoint(_home->first, _home->second, _position[b].first, _position[b].second, i / 48.0);
                samples[static_cast<size_t>(i)] = toPoint(mid.lat, mid.lon);
            }
            QPainterPath path;
            path.moveTo(samples[0]);
            for (size_t i = 1; i < samples.size(); ++i) {
                if (std::abs(samples[i].x() - samples[i - 1].x()) > w / 2.0 * _zoom) path.moveTo(samples[i]);   // do not draw across the antimeridian
                else path.lineTo(samples[i]);
            }
            if (heard) {
                color.setAlpha(fresh ? 110 : 45);
                p.setPen(QPen(color, 1.6));
            } else {
                color.setAlpha(80);
                p.setPen(QPen(color, 1.2, Qt::DashLine));
            }
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);
            if (!fresh) continue;
            // a bright spot runs from your station to the beacon (with a fading trail for a heard one); each arc has its own phase
            const double head = std::fmod(t / 2.6 + b * 0.137, 1.0);
            const int trail = heard ? 10 : 1;
            for (int k = 0; k < trail; ++k) {
                const double f = head - k * 0.018;
                if (f < 0.0) break;
                const size_t index = std::min<size_t>(48, static_cast<size_t>(std::lround(f * 48.0)));
                QColor c = FrequencyColor(heard ? shown[b].frequency : onAir);
                c.setAlpha(static_cast<int>((heard ? 255 : 150) * (1.0 - k / 10.0)));
                p.setPen(Qt::NoPen);
                p.setBrush(c);
                p.drawEllipse(samples[index], 3.6 - k * 0.26, 3.6 - k * 0.26);
            }
        }
    }

    // beacon dots, then the beacons on the air right now (pulsing ring)
    p.setFont(QFont(font().family(), 8));
    for (size_t b = 0; b < 18; ++b) {
        if (!_hasPosition[b]) continue;
        const QPointF pt = toPoint(_position[b].first, _position[b].second);
        QColor fill(120, 130, 145);   // not tried yet
        double radius = 3.5;
        if (shown[b].heard) {
            fill = FrequencyColor(shown[b].frequency);
            if (shown[b].age > kFreshSeconds) fill.setAlpha(110);
            radius = 5.0;
        } else if (shown[b].listened) {
            fill = QColor(190, 70, 70);   // listened to, not heard
        }
        p.setPen(QPen(QColor(0, 0, 0, 180), 1));
        p.setBrush(fill);
        p.drawEllipse(pt, radius, radius);
        if (shown[b].heard) {
            p.setPen(QColor(235, 240, 248));
            p.drawText(pt + QPointF(7, 4), QString::fromUtf8(hl2::beacon::kBeacons[b].call.data(), static_cast<int>(hl2::beacon::kBeacons[b].call.size())));
        }
    }
    for (int f = 0; f < 5; ++f) {
        if (_filter >= 0 && f != _filter) continue;
        const size_t b = static_cast<size_t>(hl2::beacon::BeaconOnAir(f, slot));
        if (!_hasPosition[b]) continue;
        const QPointF pt = toPoint(_position[b].first, _position[b].second);
        const double pulse = std::fmod(t * 0.9 + f * 0.2, 1.0);
        QColor ring = FrequencyColor(f);
        ring.setAlpha(static_cast<int>(220 * (1.0 - pulse)));
        p.setPen(QPen(ring, 2.0));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(pt, 6.0 + pulse * 14.0, 6.0 + pulse * 14.0);
        if (_filter >= 0) {
            p.setPen(QColor(235, 240, 248));
            p.drawText(pt + QPointF(9, -8), QString::fromUtf8(hl2::beacon::kBeacons[b].call.data(), static_cast<int>(hl2::beacon::kBeacons[b].call.size())) + " (on air)");
        }
    }

    // your station
    if (_home) {
        const QPointF q = toPoint(_home->first, _home->second);
        const double pulse = std::fmod(t * 0.6, 1.0);
        QColor glow(255, 60, 60, static_cast<int>(160 * (1.0 - pulse)));
        p.setPen(QPen(glow, 2));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(q, 6.0 + pulse * 10.0, 6.0 + pulse * 10.0);
        p.setPen(QPen(Qt::white, 2));
        p.setBrush(QColor(255, 60, 60));
        p.drawEllipse(q, 6.0, 6.0);
    }

    // legend
    p.setPen(QColor(220, 226, 236));
    int x = 8;
    for (int f = 0; f < 5; ++f) {
        p.setBrush(FrequencyColor(f));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(x + 4, h - 14), 4, 4);
        p.setPen(QColor(220, 226, 236));
        const QString label = QString::number(hl2::beacon::kFrequenciesHz[static_cast<size_t>(f)] / 1e6, 'f', 3);
        p.drawText(x + 12, h - 10, label);
        x += 12 + p.fontMetrics().horizontalAdvance(label) + 14;
    }
    p.setBrush(QColor(190, 70, 70));
    p.setPen(Qt::NoPen);
    p.drawEllipse(QPointF(x + 4, h - 14), 4, 4);
    p.setPen(QColor(220, 226, 236));
    p.drawText(x + 12, h - 10, "not heard");
    if (_zoom > 1.01) {
        p.setPen(QColor(220, 226, 236));
        p.drawText(w - 90, h - 10, QString("x%1  (double-click: reset)").arg(_zoom, 0, 'f', 1));
    }
    if (!_home) p.drawText(8, 16, "Set your location (Settings > Display > Home location) to see the arcs from your station.");
}

} // namespace hl2::gui
