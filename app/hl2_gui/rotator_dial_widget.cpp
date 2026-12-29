#include "rotator_dial_widget.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QActionGroup>
#include <QDir>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QSettings>
#include <QShowEvent>

#include "radio_constants.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {
constexpr double kPi = 3.14159265358979323846;
double DegToRad(double deg) { return deg * kPi / 180.0; }

// The shared world picture (equirectangular, whole globe), loaded the first time a map is drawn and halved to keep the memory modest.
const QImage& WorldImage() {
    static const QImage image = [] {
        QImage full(QDir(QCoreApplication::applicationDirPath()).filePath("resources/world_terrain.png"));
        if (full.isNull()) return QImage();
        return full.scaledToWidth(std::min(full.width(), 2700), Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    }();
    return image;
}
} // namespace

RotatorDialWidget::RotatorDialWidget(QWidget* parent) : QWidget(parent) {}

QStringList RotatorDialWidget::StyleNames() {
    return {"Original (world map)", "Classic ring", "Rotating card", "Arc gauge", "Beam wedge", "Segmented ring", "Compass rose",
            "Bearing board", "Compass and beam", "Round knob"};
}

// The accent colour: the one the HUD carries for RX1 or RX2 when the dial is on a HUD, the panels' accent otherwise.
QColor RotatorDialWidget::Accent() const {
    const QWidget* top = window();
    const QString name = top ? top->property("HudAccentPreset").toString() : QString();
    return name.isEmpty() ? AccentColorFor(this) : AccentColor(name);
}

void RotatorDialWidget::contextMenuEvent(QContextMenuEvent* event) {
    if (!_styleFromMenu || _clickToAim) {
        QWidget::contextMenuEvent(event);
        return;
    }
    QMenu menu(this);
    auto* group = new QActionGroup(&menu);
    const QStringList names = StyleNames();
    for (int i = 0; i < names.size(); ++i) {
        QAction* a = menu.addAction(names[i]);
        a->setCheckable(true);
        a->setChecked(i == _style);
        group->addAction(a);
    }
    QAction* chosen = menu.exec(event->globalPos());
    if (!chosen) return;
    const int index = static_cast<int>(menu.actions().indexOf(chosen));
    SetStyle(index);
    QSettings().setValue("rotator/dialStyle", index);
}


void RotatorDialWidget::SetAzimuth(bool known, int degrees) {
    _azimuthKnown = known;
    _azimuthDeg = degrees;
    update();
}

void RotatorDialWidget::SetShowMap(bool show) {
    _showMap = show;
    update();
}

void RotatorDialWidget::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    ReloadHome();   // the home locator may have been changed in Settings since the dial was last on screen
}

void RotatorDialWidget::ReloadHome() {
    QSettings settings;
    QString locator = settings.value("stats/homeLocator").toString().trimmed();
    if (locator.isEmpty()) locator = settings.value("wspr/myGrid").toString().trimmed();
    _home = MaidenheadToLatLon(locator);
    _beamDeg = std::clamp(settings.value("rotator/beamDeg", 60).toInt(), 0, 180);
    update();
}

// Azimuthal equidistant projection centred on home: distance from the centre is distance on the ground, direction is the bearing. For each
// pixel work out which place on Earth it shows and take that spot's colour from the world picture.
void RotatorDialWidget::RebuildMap(int diameter) {
    _mapCache = QImage();
    _mapCacheHome = _home;
    _mapCacheDiameter = diameter;
    const QImage& world = WorldImage();
    if (!_home || world.isNull() || diameter < 8) return;

    const double lat0 = DegToRad(_home->first), lon0 = DegToRad(_home->second);
    const double sinLat0 = std::sin(lat0), cosLat0 = std::cos(lat0);
    QImage image(diameter, diameter, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    const double r = diameter / 2.0;
    for (int y = 0; y < diameter; ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < diameter; ++x) {
            const double dx = (x + 0.5 - r) / r;
            const double dy = (r - (y + 0.5)) / r;   // up is north
            const double rho = std::sqrt(dx * dx + dy * dy);
            if (rho > 1.0) continue;
            const double c = rho * kPi;   // angular distance from home; the rim is the opposite side of the world
            const double theta = std::atan2(dx, dy);   // bearing, clockwise from north
            const double sinC = std::sin(c), cosC = std::cos(c);
            const double sinLat = std::clamp(sinLat0 * cosC + cosLat0 * sinC * std::cos(theta), -1.0, 1.0);
            const double lat = std::asin(sinLat);
            const double lon = lon0 + std::atan2(std::sin(theta) * sinC * cosLat0, cosC - sinLat0 * sinLat);
            double u = (lon + kPi) / (2.0 * kPi);
            u -= std::floor(u);
            const double v = std::clamp((kPi / 2.0 - lat) / kPi, 0.0, 0.999999);
            const QRgb pixel = world.pixel(static_cast<int>(u * world.width()) % world.width(), static_cast<int>(v * world.height()));
            // Dimmed a little, so the ticks, rings and needle stand out.
            line[x] = qRgb(qRed(pixel) * 8 / 10, qGreen(pixel) * 8 / 10, qBlue(pixel) * 8 / 10);
        }
    }
    _mapCache = image;
}

void RotatorDialWidget::SetTargetAzimuth(bool hasTarget, int degrees) {
    _hasTarget = hasTarget;
    _targetDeg = degrees;
    update();
}

void RotatorDialWidget::mousePressEvent(QMouseEvent* event) {
    if (!_clickToAim) {
        QWidget::mousePressEvent(event);
        return;
    }
    event->accept();   // taken here whatever it was: a click on the dial never reaches the HUD behind it
    if (event->button() != Qt::LeftButton || (event->modifiers() & Qt::ControlModifier)) return;
    const double side = std::min(width(), height());
    const QPointF center(width() / 2.0, height() / 2.0);
    const QPointF d = event->position() - center;
    if (std::hypot(d.x(), d.y()) > side / 2.0 || side <= 0.0) return;   // outside the dial (the corners of its square)
    int degrees = static_cast<int>(std::lround(std::atan2(d.x(), -d.y()) * 180.0 / 3.14159265358979323846));   // 0 = up, clockwise
    degrees = ((degrees % 360) + 360) % 360;
    emit AzimuthClicked(degrees);
}

void RotatorDialWidget::mouseDoubleClickEvent(QMouseEvent* event) { mousePressEvent(event); }   // a quick second click aims again

// ---- the six newer looks (2026-10-26). Everything is laid out in a 200 x 200 design grid (centre 100, dial rim 88) scaled by k.
namespace {
QPointF PolarPt(const QPointF& c, double k, double r, double deg) {
    const double t = deg * kPi / 180.0;
    return QPointF(c.x() + k * r * std::sin(t), c.y() - k * r * std::cos(t));
}
void Edged(QPainter& p, const QPointF& at, const QString& text, const QColor& colour, double px, bool /*bold*/, bool /*outline*/) {
    QFont f = p.font();
    f.setFamily("Segoe UI");
    f.setPixelSize(std::max(6, static_cast<int>(std::lround(px))));
    f.setBold(false);
    p.setFont(f);
    // As wide as the text needs (a fixed 120 clipped the readout once the dial was drawn large).
    const double wide = std::max(120.0, QFontMetricsF(f).horizontalAdvance(text) + px);
    const QRectF box(at.x() - wide / 2, at.y() - px, wide, px * 2);
    p.setPen(colour);
    p.drawText(box, Qt::AlignCenter, text);
}
void Diamond(QPainter& p, const QPointF& at, double k, double deg, const QColor& colour) {
    p.save();
    p.translate(at);
    p.rotate(deg);
    p.setPen(Qt::NoPen);
    p.setBrush(colour);
    QPolygonF d;
    d << QPointF(0, -5 * k) << QPointF(4 * k, 0) << QPointF(0, 5 * k) << QPointF(-4 * k, 0);
    p.drawPolygon(d);
    p.restore();
}
void Seg(QPainter& p, const QPointF& c, double k, double r1, double r2, double deg, const QColor& colour, double width) {
    p.setPen(QPen(colour, width * k, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(PolarPt(c, k, r1, deg), PolarPt(c, k, r2, deg));
}
void ArcPath(QPainter& p, const QPointF& c, double k, double r, double fromDeg, double sweepDeg, const QColor& colour, double width) {
    QPainterPath path;
    const QRectF box(c.x() - r * k, c.y() - r * k, 2 * r * k, 2 * r * k);
    path.arcMoveTo(box, 90.0 - fromDeg);   // Qt measures counter-clockwise from 3 o'clock; compass degrees run clockwise from 12
    path.arcTo(box, 90.0 - fromDeg, -sweepDeg);
    p.setPen(QPen(colour, width * k, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
}
const char* CompassWord(int deg) {
    static const char* const kWords[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    return kWords[(((deg % 360) + 360 + 22) / 45) % 8];
}
} // namespace

void RotatorDialWidget::PaintNewStyle(QPainter& p, const QPointF& c, double k) {
    const QColor accent = Accent();
    const QColor white(0xE8, 0xF4, 0xFF);
    const QColor dim(255, 255, 255, 90);
    const QColor back(0x0F, 0x16, 0x20, 140);
    const bool hud = _hudMode;   // no fill at all on a HUD: outlines, ticks and text only
    const int bearing = _azimuthKnown ? _azimuthDeg : 0;
    auto ring = [&](bool withBack) {
        p.setPen(QPen(hud ? QColor(255, 255, 255, 140) : dim, 1.5));
        p.setBrush(withBack && !hud ? QBrush(back) : QBrush(Qt::NoBrush));
        p.drawEllipse(c, 88 * k, 88 * k);
    };
    auto digits = [&](double y, double px) {
        Edged(p, QPointF(c.x(), c.y() + y * k), _azimuthKnown ? QString("%1\xC2\xB0").arg(_azimuthDeg) : QString::fromUtf8("\xE2\x80\x94"), white, px * k, true, hud);
    };
    auto cardinals = [&](double r, double nPx, double otherPx) {
        Edged(p, PolarPt(c, k, r, 0), "N", accent, nPx * k, true, hud);
        Edged(p, PolarPt(c, k, r, 90), "E", white, otherPx * k, false, hud);
        Edged(p, PolarPt(c, k, r, 180), "S", white, otherPx * k, false, hud);
        Edged(p, PolarPt(c, k, r, 270), "W", white, otherPx * k, false, hud);
    };
    p.setBrush(Qt::NoBrush);
    switch (_style) {
    case 1: {   // classic ring
        ring(false);
        for (int a = 0; a < 360; a += 10) Seg(p, c, k, a % 90 == 0 ? 72 : 78, 86, a, a % 90 == 0 ? white : dim, a % 90 == 0 ? 2 : 1);
        cardinals(60, 14, 12);
        if (_hasTarget) Diamond(p, PolarPt(c, k, 88, _targetDeg), k, _targetDeg, white);
        if (_azimuthKnown) {
            Seg(p, c, k, 0, 66, bearing, accent, 3);
            p.setPen(Qt::NoPen);
            p.setBrush(accent);
            p.drawPolygon(QPolygonF({PolarPt(c, k, 74, bearing), PolarPt(c, k, 58, bearing - 5), PolarPt(c, k, 58, bearing + 5)}));
            p.drawEllipse(c, 4 * k, 4 * k);
        }
        break;
    }
    case 2: {   // rotating card
        ring(true);
        for (int a = 0; a < 360; a += 5) Seg(p, c, k, a % 10 == 0 ? 74 : 80, 86, a - bearing, a % 30 == 0 ? white : dim, a % 30 == 0 ? 2 : 1);
        for (int a = 0; a < 360; a += 30) {
            const QString label = a == 0 ? "N" : a == 90 ? "E" : a == 180 ? "S" : a == 270 ? "W" : QString::number(a / 10);
            Edged(p, PolarPt(c, k, 62, a - bearing), label, a == 0 ? accent : white, (a % 90 == 0 ? 13 : 10) * k, a % 90 == 0, hud);
        }
        if (_hasTarget) Diamond(p, PolarPt(c, k, 88, _targetDeg - bearing), k, _targetDeg - bearing, accent);
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawPolygon(QPolygonF({QPointF(c.x(), c.y() - 86 * k), QPointF(c.x() - 6 * k, c.y() - 94 * k), QPointF(c.x() + 6 * k, c.y() - 94 * k)}));
        digits(4, 30);
        break;
    }
    case 3: {   // arc gauge
        ArcPath(p, c, k, 80, 225, 270, QColor(255, 255, 255, 46), 10);
        if (_azimuthKnown) ArcPath(p, c, k, 80, 225, std::max(1.0, 270.0 * bearing / 360.0), accent, 10);
        for (int a = 0; a <= 270; a += 45) Seg(p, c, k, 92, 97, 225 + a, dim, 1.5);
        if (_hasTarget) Seg(p, c, k, 68, 94, 225 + 270.0 * _targetDeg / 360.0, white, 3);
        digits(-6, 38);
        if (_azimuthKnown) Edged(p, QPointF(c.x(), c.y() + 24 * k), CompassWord(bearing), accent, 13 * k, true, hud);
        if (_hasTarget) Edged(p, QPointF(c.x(), c.y() + 50 * k), QString("target %1\xC2\xB0").arg(_targetDeg), white, 11 * k, false, hud);
        break;
    }
    case 4: {   // beam wedge
        ring(true);
        p.setPen(QPen(QColor(255, 255, 255, 90), 0.7 * k, Qt::DotLine));
        p.setBrush(Qt::NoBrush);
        for (int r : {29, 58}) p.drawEllipse(c, r * k, r * k);
        for (int a = 0; a < 360; a += 45) Seg(p, c, k, 0, 88, a, QColor(255, 255, 255, 40), 0.6);
        if (_azimuthKnown) {
            constexpr double kBeam = 40.0;
            QPainterPath wedge;
            wedge.moveTo(c);
            wedge.lineTo(PolarPt(c, k, 88, bearing - kBeam / 2));
            const QRectF box(c.x() - 88 * k, c.y() - 88 * k, 176 * k, 176 * k);
            wedge.arcTo(box, 90.0 - (bearing - kBeam / 2), -kBeam);
            wedge.closeSubpath();
            p.setPen(QPen(accent, 1.5));
            p.setBrush(hud ? QBrush(Qt::NoBrush) : QBrush(QColor(accent.red(), accent.green(), accent.blue(), 90)));
            p.drawPath(wedge);
            Seg(p, c, k, 0, 88, bearing, accent, 2.5);
            p.setPen(QPen(QColor(accent.red(), accent.green(), accent.blue(), 150), 1.5 * k, Qt::DashLine, Qt::RoundCap));
            p.drawLine(PolarPt(c, k, 40, bearing + 180), PolarPt(c, k, 88, bearing + 180));
        }
        cardinals(95, 12, 11);
        if (_hasTarget) Diamond(p, PolarPt(c, k, 70, _targetDeg), k, _targetDeg, white);
        p.setPen(Qt::NoPen);
        p.setBrush(white);
        p.drawEllipse(c, 3.5 * k, 3.5 * k);
        break;
    }
    case 5: {   // segmented ring
        for (int a = 0; a < 360; a += 5) {
            const double d = std::abs(std::fmod(a - bearing + 540.0, 360.0) - 180.0);
            const bool on = _azimuthKnown && d < 2.5, near = _azimuthKnown && d < 12;
            Seg(p, c, k, 74, 86, a, on ? accent : near ? QColor(accent.red(), accent.green(), accent.blue(), 115) : QColor(255, 255, 255, 46), on ? 5 : 3);
        }
        if (_hasTarget) Seg(p, c, k, 66, 70, std::lround(_targetDeg / 5.0) * 5, white, 3);
        cardinals(54, 13, 11);
        digits(2, 26);
        break;
    }
    case 6: {   // compass rose
        ring(false);
        p.setPen(QPen(QColor(255, 255, 255, 90), 0.7 * k));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, 80 * k, 80 * k);
        for (int a = 0; a < 360; a += 45) {
            const bool big = a % 90 == 0;
            const QColor base = a == 0 ? accent : white;
            const QPolygonF star({PolarPt(c, k, big ? 74 : 52, a), PolarPt(c, k, 10, a - 14), c, PolarPt(c, k, 10, a + 14)});
            p.setPen(hud ? QPen(QColor(base.red(), base.green(), base.blue(), 150), 1) : QPen(Qt::NoPen));
            p.setBrush(hud ? QBrush(Qt::NoBrush) : QBrush(QColor(base.red(), base.green(), base.blue(), big ? 140 : 64)));
            p.drawPolygon(star);
        }
        cardinals(92, 11, 10);
        if (_hasTarget) Diamond(p, PolarPt(c, k, 80, _targetDeg), k, _targetDeg, white);
        if (_azimuthKnown) {
            Seg(p, c, k, 0, 80, bearing, accent, 3.5);
            p.setPen(Qt::NoPen);
            p.setBrush(accent);
            p.drawPolygon(QPolygonF({PolarPt(c, k, 86, bearing), PolarPt(c, k, 70, bearing - 5), PolarPt(c, k, 70, bearing + 5)}));
            p.drawEllipse(c, 5 * k, 5 * k);
        }
        break;
    }
    case 7: {   // bearing board (2026-12-09): the big bearing, the eight compass points lit near it, both ways round to the target
        ring(true);
        for (int a = 0; a < 360; a += 45) {
            const double off = std::abs(std::fmod(a - bearing + 540.0, 360.0) - 180.0);
            const bool near = _azimuthKnown && off < 23.0;
            if (near) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(accent.red(), accent.green(), accent.blue(), 70));
                p.drawEllipse(PolarPt(c, k, 74, a), 15 * k, 15 * k);
            }
            Edged(p, PolarPt(c, k, 74, a), CompassWord(a), near ? accent : white, (a % 90 == 0 ? 13 : 10) * k, a % 90 == 0, hud);
        }
        if (_hasTarget) Diamond(p, PolarPt(c, k, 92, _targetDeg), k, _targetDeg, QColor(255, 176, 0));
        digits(-6, 44);
        if (_hasTarget) {
            Edged(p, QPointF(c.x(), c.y() + 30 * k), QString("target %1°").arg(_targetDeg), QColor(255, 176, 0), 12 * k, false, hud);
            Edged(p, QPointF(c.x(), c.y() + 46 * k), QString("long path %1°").arg((_targetDeg + 180) % 360), dim, 8 * k, false, hud);
        } else if (_azimuthKnown) {
            Edged(p, QPointF(c.x(), c.y() + 30 * k), CompassWord(bearing), accent, 13 * k, true, hud);
        }
        break;
    }
    case 8: {   // compass and beam: tick marks, a beam wedge, the target as an amber marker with a line to it
        ring(true);
        for (int a = 0; a < 360; a += 10) Seg(p, c, k, a % 90 == 0 ? 76 : 82, 87, a, a % 90 == 0 ? white : dim, a % 90 == 0 ? 2 : 1);
        if (_azimuthKnown) {
            constexpr double kBeam = 40.0;
            QPainterPath wedge;
            wedge.moveTo(c);
            wedge.lineTo(PolarPt(c, k, 74, bearing - kBeam / 2));
            const QRectF box(c.x() - 74 * k, c.y() - 74 * k, 148 * k, 148 * k);
            wedge.arcTo(box, 90.0 - (bearing - kBeam / 2), -kBeam);
            wedge.closeSubpath();
            p.setPen(QPen(accent, 1.5));
            p.setBrush(hud ? QBrush(Qt::NoBrush) : QBrush(QColor(accent.red(), accent.green(), accent.blue(), 70)));
            p.drawPath(wedge);
            Seg(p, c, k, 0, 74, bearing, accent, 3);
        }
        if (_hasTarget) {
            p.setPen(QPen(QColor(255, 176, 0, 160), 1.2 * k, Qt::DashLine));
            p.drawLine(c, PolarPt(c, k, 74, _targetDeg));
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 176, 0));
            p.drawEllipse(PolarPt(c, k, 74, _targetDeg), 5 * k, 5 * k);
        }
        cardinals(62, 12, 10);
        p.setPen(Qt::NoPen);
        p.setBrush(white);
        p.drawEllipse(c, 3.5 * k, 3.5 * k);
        digits(24, 24);
        if (_hasTarget) Edged(p, QPointF(c.x(), c.y() + 42 * k), QString("to %1°").arg(_targetDeg), QColor(255, 176, 0), 11 * k, false, hud);
        break;
    }
    case 9: {   // round knob: the same look as the Tuning Dial window
        p.setPen(QPen(QColor(110, 110, 118), 5 * k));
        p.setBrush(hud ? QBrush(Qt::NoBrush) : QBrush(Qt::black));
        p.drawEllipse(c, 86 * k, 86 * k);
        for (int a = 0; a < 360; a += 90) Seg(p, c, k, 62, 74, a, a == 0 ? white : QColor(60, 60, 60), a == 0 ? 3 : 2);
        if (_hasTarget) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 176, 0));
            p.drawEllipse(PolarPt(c, k, 68, _targetDeg), 6 * k, 6 * k);
        }
        if (_azimuthKnown) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 255, 120));
            p.drawEllipse(PolarPt(c, k, 68, bearing), 8 * k, 8 * k);
        }
        Edged(p, QPointF(c.x(), c.y() - 26 * k), "ROTATOR", QColor(154, 154, 162), 12 * k, false, hud);
        Edged(p, QPointF(c.x(), c.y() + 2 * k), _azimuthKnown ? QString("%1°").arg(_azimuthDeg) : QString::fromUtf8("—"), QColor(0, 255, 120), 32 * k, true, hud);
        if (_hasTarget) Edged(p, QPointF(c.x(), c.y() + 30 * k), QString("to %1°").arg(_targetDeg), QColor(255, 176, 0), 12 * k, false, hud);
        break;
    }
    default:
        break;
    }
}

void RotatorDialWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const int side = std::min(width(), height());
    const QRectF dialRect((width() - side) / 2.0, (height() - side) / 2.0, side, side);
    if (_style > 0) {
        PaintNewStyle(painter, dialRect.center(), std::max(0.1, (side / 2.0 - 3.0) / 100.0));
        return;
    }
    const double radius = side / 2.0 - 14.0; // margin for the N/E/S/W labels outside the rim
    const QPointF center = dialRect.center();
    if (radius <= 0.0) return;

    // Backing circle
    if (_hudMode) {
        painter.setPen(QPen(QColor(255, 255, 255, 140), 1.5));   // the rim only: no fill at all on a HUD
        painter.setBrush(Qt::NoBrush);
    } else {
        painter.setPen(QPen(QColor(0x40, 0x40, 0x40), 2));
        painter.setBrush(QColor(0x15, 0x17, 0x1b));
    }
    painter.drawEllipse(center, radius, radius);

    // The world map, clipped to the dial, with a ring every 5000 km (the rim is 20015 km, half way round the Earth).
    if (_showMap && _home && !_hudMode) {
        const int diameter = static_cast<int>(std::lround(radius * 2.0));
        if (diameter != _mapCacheDiameter || _mapCacheHome != _home) RebuildMap(diameter);
        if (!_mapCache.isNull()) {
            painter.save();
            QPainterPath clip;
            clip.addEllipse(center, radius - 1.0, radius - 1.0);
            painter.setClipPath(clip);
            painter.drawImage(QPointF(center.x() - diameter / 2.0, center.y() - diameter / 2.0), _mapCache);
            painter.setClipping(false);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(255, 255, 255, 60), 1, Qt::DashLine));
            for (int km = 5000; km < 20015; km += 5000) painter.drawEllipse(center, radius * km / 20015.0, radius * km / 20015.0);
            painter.restore();
        }
    }

    // The beam: what the antenna covers around its heading. Outline only on a HUD (no fills there).
    if (_azimuthKnown && _beamDeg > 0) {
        const QRectF circle(center.x() - radius, center.y() - radius, radius * 2.0, radius * 2.0);
        QColor edge = AccentColorFor(this);
        edge.setAlpha(170);
        QColor fill = edge;
        fill.setAlpha(55);
        painter.setPen(QPen(edge, 1.2));
        painter.setBrush(_hudMode ? QBrush(Qt::NoBrush) : QBrush(fill));
        painter.drawPie(circle, static_cast<int>((90.0 - (_azimuthDeg + _beamDeg / 2.0)) * 16.0), _beamDeg * 16);
        painter.setBrush(Qt::NoBrush);
    }

    // Tick marks every 30°, longer at the 4 cardinals - drawn via
    // painter.rotate() around the dial centre so 0° (North) is straight
    // up and positive degrees go clockwise, matching real compass
    // convention (Qt's own rotate() is clockwise for a y-down coordinate
    // system, exactly what's wanted here - see this file's own remarks
    // for why the needle/target marker below use the same trick).
    painter.setPen(_hudMode ? QPen(QColor(255, 255, 255, 150), 1) : QPen(QColor(0x60, 0x60, 0x60), 1));
    for (int deg = 0; deg < 360; deg += 30) {
        painter.save();
        painter.translate(center);
        painter.rotate(deg);
        double tickLen = (deg % 90 == 0) ? 10.0 : 6.0;
        painter.drawLine(QPointF(0, -radius), QPointF(0, -radius + tickLen));
        painter.restore();
    }

    // N/E/S/W labels - placed via plain trig (not painter.rotate()) so
    // the TEXT itself stays upright rather than rotating with the dial.
    QFont labelFont = painter.font();
    labelFont.setPixelSize(11);
    painter.setFont(labelFont);
    static const std::array<std::pair<int, const char*>, 4> kCardinals = {{{0, "N"}, {90, "E"}, {180, "S"}, {270, "W"}}};
    const double labelRadius = radius - 16.0;
    for (const auto& [deg, label] : kCardinals) {
        double x = center.x() + labelRadius * std::sin(DegToRad(deg));
        double y = center.y() - labelRadius * std::cos(DegToRad(deg));
        const QRectF box(x - 10, y - 8, 20, 16);
        painter.setPen(QColor(0, 0, 0, 200));   // a dark edge keeps the letter readable over the map
        for (const QPointF& d : {QPointF(-1, 0), QPointF(1, 0), QPointF(0, -1), QPointF(0, 1)}) painter.drawText(box.translated(d), Qt::AlignCenter, QString::fromLatin1(label));
        painter.setPen(QColor(0xE0, 0xE0, 0xE0));
        painter.drawText(box, Qt::AlignCenter, QString::fromLatin1(label));
    }

    // Target marker - a short thick tick at the rim showing the last
    // commanded azimuth (GoToAzimuth), distinct in colour from the live
    // needle so "where it's headed" and "where it actually is" never look
    // like the same thing at a glance.
    if (_hasTarget) {
        painter.save();
        painter.translate(center);
        painter.rotate(_targetDeg);
        painter.setPen(QPen(QColor(0xFF, 0xD8, 0x70), 3));
        painter.drawLine(QPointF(0, -radius), QPointF(0, -radius + 16.0));
        painter.restore();
    }

    if (_azimuthKnown) {
        // Needle - a simple filled triangle from centre to near the rim,
        // plus a small hub circle. AccentColor() so it follows the app's
        // own accent-colour theme picker like every other live indicator.
        painter.save();
        painter.translate(center);
        painter.rotate(_azimuthDeg);
        QColor needleColor = AccentColorFor(this);
        painter.setPen(Qt::NoPen);
        painter.setBrush(needleColor);
        QPolygonF needle;
        needle << QPointF(-4, 10) << QPointF(0, -(radius - 18.0)) << QPointF(4, 10);
        painter.drawPolygon(needle);
        painter.setBrush(needleColor.darker(140));
        painter.drawEllipse(QPointF(0, 0), 6.0, 6.0);
        painter.restore();
    } else {
        painter.setPen(QColor(0x80, 0x80, 0x80));
        QFont noDataFont = painter.font();
        noDataFont.setPixelSize(13);
        painter.setFont(noDataFont);
        painter.drawText(dialRect, Qt::AlignCenter, QString::fromUtf8("—"));
    }
}

} // namespace hl2::gui
