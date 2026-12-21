#pragma once

// The Modern console's own tile icons, drawn here so they take the console's colours.
#include <QColor>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

namespace hl2::gui {

enum class TcIcon { Nr, Nb, Notch, Agc, Squelch, Rit, Split };

inline QPixmap DrawTcIcon(TcIcon icon, const QColor& colour) {
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(colour, 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    auto line = [&p](std::initializer_list<QPointF> points) {
        QPainterPath path(*points.begin());
        for (const QPointF& at : points) path.lineTo(at);
        p.drawPath(path);
    };
    switch (icon) {
        case TcIcon::Nr:   // noise on the left, a clean wave on the right
            line({{4, 32}, {9, 22}, {14, 40}, {19, 26}, {24, 36}, {30, 32}});
            line({{30, 32}, {35, 18}, {41, 14}, {46, 32}, {51, 50}, {57, 46}, {61, 32}});
            break;
        case TcIcon::Nb:   // a spike, struck out
            line({{6, 46}, {24, 46}, {31, 12}, {38, 46}, {58, 46}});
            line({{14, 12}, {50, 56}});
            break;
        case TcIcon::Notch:   // a level line with one narrow dip
            line({{5, 20}, {22, 20}, {32, 52}, {42, 20}, {59, 20}});
            break;
        case TcIcon::Agc:   // uneven levels held under one line
            for (const auto& [x, top] : {std::pair{12, 36}, std::pair{25, 24}, std::pair{38, 42}, std::pair{51, 28}}) line({{qreal(x), 54}, {qreal(x), qreal(top)}});
            line({{6, 12}, {58, 12}});
            break;
        case TcIcon::Squelch:   // a loudspeaker with a cross
            line({{8, 24}, {18, 24}, {30, 12}, {30, 52}, {18, 40}, {8, 40}, {8, 24}});
            line({{40, 24}, {56, 40}});
            line({{56, 24}, {40, 40}});
            break;
        case TcIcon::Rit:   // nudge left or right of a centre mark
            line({{32, 12}, {32, 52}});
            line({{20, 22}, {8, 32}, {20, 42}});
            line({{44, 22}, {56, 32}, {44, 42}});
            break;
        case TcIcon::Split:   // one path becoming two
            line({{6, 32}, {24, 32}, {42, 14}, {56, 14}});
            line({{24, 32}, {42, 50}, {56, 50}});
            break;
    }
    return pixmap;
}

inline QIcon TcTileIcon(TcIcon icon, const QColor& off, const QColor& on) {
    QIcon result;
    result.addPixmap(DrawTcIcon(icon, off), QIcon::Normal, QIcon::Off);
    result.addPixmap(DrawTcIcon(icon, on), QIcon::Normal, QIcon::On);
    result.addPixmap(DrawTcIcon(icon, QColor(90, 90, 94)), QIcon::Disabled, QIcon::Off);
    return result;
}

} // namespace hl2::gui
