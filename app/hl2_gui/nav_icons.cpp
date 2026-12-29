#include "nav_icons.hpp"

#include <cmath>

#include <QColor>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

namespace hl2::gui::icons {

namespace {

// Draws one icon onto a transparent square pixmap using the given pen
// color - shared setup (pen width/cap/join, antialiasing) for every
// icon below, so each Draw*() function only needs to add its own shape.
QPixmap Render(NavIcon icon, int sizePx, const QColor& color) {
    QPixmap pm(sizePx, sizePx);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color);
    pen.setWidthF(sizePx * 0.09);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    const double s = sizePx;
    const double cx = s / 2.0;

    switch (icon) {
    case NavIcon::Receive: {
        // A dot with two radiating arcs above it - "receiving a signal".
        p.setBrush(color);
        p.drawEllipse(QPointF(cx, s * 0.78), s * 0.06, s * 0.06);
        p.setBrush(Qt::NoBrush);
        for (double r : {0.22, 0.36}) {
            QRectF arcRect(cx - s * r, s * 0.78 - s * r, s * r * 2, s * r * 2);
            p.drawArc(arcRect, 45 * 16, 90 * 16);
        }
        break;
    }
    case NavIcon::Favorites: {
        // A 5-point star.
        QPainterPath star;
        const double outerR = s * 0.42;
        const double innerR = s * 0.18;
        const double cy = s * 0.52;
        for (int i = 0; i < 10; i++) {
            double r = (i % 2 == 0) ? outerR : innerR;
            double angle = -M_PI / 2.0 + i * M_PI / 5.0;
            QPointF pt(cx + r * std::cos(angle), cy + r * std::sin(angle));
            if (i == 0) star.moveTo(pt);
            else star.lineTo(pt);
        }
        star.closeSubpath();
        p.drawPath(star);
        break;
    }
    case NavIcon::Spectrum: {
        // Four bars of varying height, like a live spectrum/equalizer.
        const double baseline = s * 0.82;
        const double barW = s * 0.11;
        const double heights[4] = {0.30, 0.55, 0.40, 0.65};
        const double xs[4] = {0.22, 0.42, 0.62, 0.82};
        for (int i = 0; i < 4; i++) {
            double x = s * xs[i];
            double h = s * heights[i];
            p.drawLine(QPointF(x, baseline), QPointF(x, baseline - h));
        }
        (void)barW;
        break;
    }
    case NavIcon::Transmit: {
        // Mirror of Receive, arcs above pointing outward from a dot -
        // "sending a signal" (visually distinct enough at nav-rail size
        // via the accompanying label; both being antenna-ish icons is
        // intentional, RX and TX are the same physical antenna).
        p.setBrush(color);
        p.drawEllipse(QPointF(cx, s * 0.78), s * 0.06, s * 0.06);
        p.setBrush(Qt::NoBrush);
        for (double r : {0.22, 0.36}) {
            QRectF arcRect(cx - s * r, s * 0.78 - s * r, s * r * 2, s * r * 2);
            p.drawArc(arcRect, 30 * 16, 120 * 16);
        }
        break;
    }
    case NavIcon::GraphicEq: {
        // Three vertical slider tracks with a handle tick on each, at
        // different heights - classic graphic-EQ icon.
        const double xs[3] = {0.28, 0.5, 0.72};
        const double handleY[3] = {0.35, 0.6, 0.45};
        for (int i = 0; i < 3; i++) {
            double x = s * xs[i];
            p.drawLine(QPointF(x, s * 0.18), QPointF(x, s * 0.82));
            double hy = s * handleY[i];
            p.drawLine(QPointF(x - s * 0.09, hy), QPointF(x + s * 0.09, hy));
        }
        break;
    }
    case NavIcon::Cfc: {
        // Two arrows pointing toward a center line - "compression".
        double midY = s * 0.5;
        p.drawLine(QPointF(cx, s * 0.2), QPointF(cx, s * 0.8));
        QPainterPath leftArrow;
        leftArrow.moveTo(s * 0.18, midY - s * 0.14);
        leftArrow.lineTo(s * 0.32, midY);
        leftArrow.lineTo(s * 0.18, midY + s * 0.14);
        p.drawPath(leftArrow);
        QPainterPath rightArrow;
        rightArrow.moveTo(s * 0.82, midY - s * 0.14);
        rightArrow.lineTo(s * 0.68, midY);
        rightArrow.lineTo(s * 0.82, midY + s * 0.14);
        p.drawPath(rightArrow);
        break;
    }
    case NavIcon::Dexp: {
        // A downward-pointing arrow through a dashed threshold line, into
        // a flat gated line below - "noise gate/downward expander".
        double dashY = s * 0.38;
        QPen dashPen = pen;
        dashPen.setStyle(Qt::DashLine);
        dashPen.setWidthF(sizePx * 0.06);
        p.setPen(dashPen);
        p.drawLine(QPointF(s * 0.18, dashY), QPointF(s * 0.82, dashY));
        p.setPen(pen);
        p.drawLine(QPointF(cx, s * 0.16), QPointF(cx, dashY - s * 0.02));
        QPainterPath arrowHead;
        arrowHead.moveTo(cx - s * 0.12, dashY - s * 0.14);
        arrowHead.lineTo(cx, dashY - s * 0.02);
        arrowHead.lineTo(cx + s * 0.12, dashY - s * 0.14);
        p.drawPath(arrowHead);
        p.drawLine(QPointF(s * 0.32, s * 0.78), QPointF(s * 0.68, s * 0.78));
        break;
    }
    case NavIcon::AntennaSwitch: {
        // A vertical mast with two angled branches and a small switch
        // dot - distinct from Receive's plain radiating-arcs shape.
        p.drawLine(QPointF(cx, s * 0.82), QPointF(cx, s * 0.42));
        p.drawLine(QPointF(cx, s * 0.42), QPointF(s * 0.22, s * 0.18));
        p.drawLine(QPointF(cx, s * 0.42), QPointF(s * 0.78, s * 0.18));
        p.setBrush(color);
        p.drawEllipse(QPointF(cx, s * 0.42), s * 0.07, s * 0.07);
        break;
    }
    case NavIcon::Amplifier: {
        // A lightning bolt - power/amplification.
        QPainterPath bolt;
        bolt.moveTo(s * 0.55, s * 0.15);
        bolt.lineTo(s * 0.30, s * 0.55);
        bolt.lineTo(s * 0.47, s * 0.55);
        bolt.lineTo(s * 0.40, s * 0.85);
        bolt.lineTo(s * 0.68, s * 0.42);
        bolt.lineTo(s * 0.50, s * 0.42);
        bolt.closeSubpath();
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        p.drawPath(bolt);
        break;
    }
    case NavIcon::Settings: {
        // Three horizontal bars - the standard "hamburger menu" glyph,
        // hand-drawn rather than sourced from an icon font (see this
        // file's own top-of-file remarks on why).
        for (double y : {0.28, 0.5, 0.72}) p.drawLine(QPointF(s * 0.16, s * y), QPointF(s * 0.84, s * y));
        break;
    }
    case NavIcon::Controls: {
        // Three HORIZONTAL slider tracks with a round handle at a
        // different x on each - deliberately the "sideways" twin of
        // GraphicEq's vertical tracks, so the two read as clearly
        // different controls at toolbar size despite both being "sliders".
        const double ys[3] = {0.30, 0.52, 0.74};
        const double handleX[3] = {0.62, 0.35, 0.55};
        for (int i = 0; i < 3; i++) {
            double y = s * ys[i];
            p.drawLine(QPointF(s * 0.16, y), QPointF(s * 0.84, y));
            p.setBrush(color);
            p.drawEllipse(QPointF(s * handleX[i], y), s * 0.06, s * 0.06);
            p.setBrush(Qt::NoBrush);
        }
        break;
    }
    case NavIcon::RxMeters: {
        // A half-circle gauge with a needle - "metering", visually
        // distinct from Spectrum/Meters' own vertical-bar glyph.
        QRectF arcRect(s * 0.16, s * 0.20, s * 0.68, s * 0.68);
        p.drawArc(arcRect, 0 * 16, 180 * 16);
        p.drawLine(QPointF(cx, s * 0.78), QPointF(cx, s * 0.78));
        QPainterPath needle;
        needle.moveTo(cx, s * 0.78);
        needle.lineTo(s * 0.62, s * 0.42);
        p.drawPath(needle);
        p.setBrush(color);
        p.drawEllipse(QPointF(cx, s * 0.78), s * 0.05, s * 0.05);
        p.setBrush(Qt::NoBrush);
        break;
    }
    case NavIcon::Logbook: {
        // An open book - two pages splayed from a center spine, plus a
        // couple of "ruled line" strokes on each page - visually distinct
        // from every meter/slider glyph above (this is the only icon in
        // this set representing a written record, not a live reading).
        QPainterPath leftPage;
        leftPage.moveTo(cx, s * 0.28);
        leftPage.lineTo(s * 0.16, s * 0.22);
        leftPage.lineTo(s * 0.16, s * 0.76);
        leftPage.lineTo(cx, s * 0.82);
        p.drawPath(leftPage);
        QPainterPath rightPage;
        rightPage.moveTo(cx, s * 0.28);
        rightPage.lineTo(s * 0.84, s * 0.22);
        rightPage.lineTo(s * 0.84, s * 0.76);
        rightPage.lineTo(cx, s * 0.82);
        p.drawPath(rightPage);
        p.drawLine(QPointF(cx, s * 0.28), QPointF(cx, s * 0.82)); // spine
        QPen thinPen = pen;
        thinPen.setWidthF(sizePx * 0.05);
        p.setPen(thinPen);
        for (double y : {0.42, 0.54}) {
            p.drawLine(QPointF(s * 0.22, s * y), QPointF(cx - s * 0.05, s * (y + 0.03)));
            p.drawLine(QPointF(cx + s * 0.05, s * (y + 0.03)), QPointF(s * 0.78, s * y));
        }
        break;
    }
    }

    p.end();
    return pm;
}

} // namespace

QIcon MakeNavIcon(NavIcon icon, int sizePx, const QColor& normalColor, const QColor& checkedColor) {
    QIcon result;
    result.addPixmap(Render(icon, sizePx, normalColor), QIcon::Normal, QIcon::Off);
    result.addPixmap(Render(icon, sizePx, checkedColor), QIcon::Normal, QIcon::On);
    return result;
}

} // namespace hl2::gui::icons
