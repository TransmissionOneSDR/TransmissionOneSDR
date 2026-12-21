#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QImage>

// The world terrain picture (resources/world_terrain.png, 5400x2700) shrunk once to 2048x1024 and shared by the small maps (Where I'm Heard, Beacon
// Monitor), so each does not keep its own 58 MB copy in memory. The picture is an equirectangular world map, the same layout the map code projects onto.
namespace hl2::gui {

inline const QImage& SharedWorldTerrainSmall() {
    static const QImage image = [] {
        QImage full(QDir(QCoreApplication::applicationDirPath()).filePath("resources/world_terrain.png"));
        if (full.isNull()) return QImage();
        return full.scaled(2048, 1024, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }();
    return image;
}

} // namespace hl2::gui
