#pragma once

#include <algorithm>
#include <cmath>
#include <utility>

#include <QApplication>
#include <QColorDialog>
#include <QImage>
#include <QConicalGradient>
#include <QLinearGradient>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRandomGenerator>
#include <QSettings>

/// A brushed aluminium finish in the user's own colours (user, 2026-12-14), for the audio interface panels.
namespace hl2::gui {

struct MetalLook {
    bool on = true;
    QColor face{28, 29, 33};        // the background
    QColor button{174, 179, 185};   // buttons and knobs
    QColor outline{224, 32, 46};    // the edge round the face, and what is switched on
    [[nodiscard]] QString Key() const { return QString(on ? "1" : "0") + face.name() + button.name() + outline.name(); }
};

inline MetalLook LoadMetal(const QString& prefix, const MetalLook& usual = {}) {
    const QSettings s;
    const auto colour = [&](const char* name, const QColor& fallback) {
        const QColor c(s.value(prefix + name, fallback.name()).toString());
        return c.isValid() ? c : fallback;
    };
    return {s.value(prefix + "/on", usual.on).toBool(), colour("/face", usual.face), colour("/button", usual.button),
            colour("/outline", usual.outline)};
}

inline void SaveMetal(const QString& prefix, const MetalLook& look) {
    QSettings s;
    s.setValue(prefix + "/on", look.on);
    s.setValue(prefix + "/face", look.face.name());
    s.setValue(prefix + "/button", look.button.name());
    s.setValue(prefix + "/outline", look.outline.name());
}

/// Dark lettering on a light colour, light on a dark one.
inline QColor InkOn(const QColor& c) {
    return 0.299 * c.red() + 0.587 * c.green() + 0.114 * c.blue() > 120.0 ? QColor(21, 23, 27) : QColor(242, 243, 245);
}

/// The grain: fine horizontal streaks on nothing, made once and tiled, so it is as fine on a large face as on a button.
inline const QPixmap& BrushGrain() {
    static const QPixmap grain = [] {
        constexpr int kWide = 512, kHigh = 256;
        QImage image(kWide, kHigh, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter p(&image);
        QRandomGenerator random(7);   // the same grain every time
        for (int i = 0; i < kHigh * 14; ++i) {
            const int y = random.bounded(kHigh), x = random.bounded(kWide), length = 24 + random.bounded(220);
            const QColor c = random.bounded(2) ? QColor(255, 255, 255, random.bounded(34)) : QColor(0, 0, 0, random.bounded(32));
            p.fillRect(x, y, length, 1, c);
            if (x + length > kWide) p.fillRect(x - kWide, y, length, 1, c);   // round the edge, so the tiles join
        }
        p.end();
        return QPixmap::fromImage(image);
    }();
    return grain;
}

/// A brushed plate: bands of light across the colour, then the grain, clipped to rounded corners.
inline void PaintBrushed(QPainter& painter, const QRectF& area, const QColor& colour, double radius) {
    painter.save();
    QPainterPath shape;
    shape.addRoundedRect(area, radius, radius);
    painter.setClipPath(shape, Qt::IntersectClip);
    QLinearGradient light(area.topLeft(), area.bottomLeft());
    for (const auto& [at, factor] : {std::pair{0.0, 128}, std::pair{0.18, 102}, std::pair{0.42, 120}, std::pair{0.68, 88}, std::pair{0.86, 106},
                                     std::pair{1.0, 72}}) {
        light.setColorAt(at, colour.lighter(factor));
    }
    painter.fillRect(area, light);
    painter.drawTiledPixmap(area, BrushGrain());
    painter.restore();
}

/// A turned metal disc: the knobs and the rings round the sockets.
inline void PaintBrushedDisc(QPainter& painter, const QPointF& centre, double radius, const QColor& colour) {
    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 110));
    painter.drawEllipse(centre + QPointF(0, radius * 0.14), radius * 1.02, radius * 1.02);
    QConicalGradient turned(centre, 0.0);
    for (const auto& [at, factor] : {std::pair{0.0, 105}, std::pair{0.12, 150}, std::pair{0.25, 90}, std::pair{0.38, 68}, std::pair{0.5, 105},
                                     std::pair{0.62, 150}, std::pair{0.75, 90}, std::pair{0.88, 68}, std::pair{1.0, 105}}) {
        turned.setColorAt(at, colour.lighter(factor));
    }
    painter.setBrush(turned);
    painter.drawEllipse(centre, radius, radius);
    QRandomGenerator random(11);
    painter.setBrush(Qt::NoBrush);
    for (double r = 2.0; r < radius - 1.0; r += 0.9) {
        painter.setPen(QPen(random.bounded(2) ? QColor(255, 255, 255, random.bounded(40)) : QColor(0, 0, 0, random.bounded(32)), 0.5));
        painter.drawEllipse(centre, r, r);
    }
    painter.setPen(QPen(QColor(255, 255, 255, 80), 0.8));
    painter.drawEllipse(centre, radius - 0.5, radius - 0.5);
    painter.restore();
}

/// The "Brushed aluminium" submenu: on or off, ready-made colours, and each colour by itself. Choices are saved; whoever
/// wears the look notices and repaints.
inline void FillMetalMenu(QMenu& menu, const QString& prefix, const MetalLook& usual = {}) {
    QMenu* metal = menu.addMenu("Brushed aluminium");
    QAction* on = metal->addAction("Brushed aluminium on");
    on->setCheckable(true);
    on->setChecked(LoadMetal(prefix, usual).on);
    QObject::connect(on, &QAction::triggered, metal, [prefix, usual](bool checked) {
        MetalLook look = LoadMetal(prefix, usual);
        look.on = checked;
        SaveMetal(prefix, look);
    });
    metal->addSeparator();
    const std::pair<const char*, MetalLook> presets[] = {
        {"Black and red", {true, QColor(28, 29, 33), QColor(174, 179, 185), QColor(224, 32, 46)}},
        {"Silver", {true, QColor(174, 179, 185), QColor(194, 198, 204), QColor(217, 115, 26)}},
        {"Graphite", {true, QColor(58, 62, 69), QColor(86, 91, 99), QColor(255, 176, 0)}},
        {"Blue", {true, QColor(31, 78, 134), QColor(174, 179, 185), QColor(53, 168, 255)}},
        {"Red", {true, QColor(156, 24, 34), QColor(185, 189, 195), QColor(232, 232, 234)}},
    };
    for (const auto& [name, preset] : presets) {
        QObject::connect(metal->addAction(name), &QAction::triggered, metal, [prefix, preset] { SaveMetal(prefix, preset); });
    }
    metal->addSeparator();
    const auto pick = [metal, prefix, usual](const char* text, QColor MetalLook::* which) {
        QObject::connect(metal->addAction(text), &QAction::triggered, metal, [prefix, usual, which, text] {
            MetalLook look = LoadMetal(prefix, usual);
            const QColor chosen = QColorDialog::getColor(look.*which, QApplication::activeWindow(), QString(text).remove("..."));
            if (!chosen.isValid()) return;
            look.*which = chosen;
            look.on = true;
            SaveMetal(prefix, look);
        });
    };
    pick("Background colour...", &MetalLook::face);
    pick("Button colour...", &MetalLook::button);
    pick("Outline colour...", &MetalLook::outline);
}

} // namespace hl2::gui
