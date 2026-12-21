#pragma once

#include <QApplication>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <algorithm>

#include "video_background.hpp"

// Spectrum background picture (2026-10-10, user: "make it work properly... separate pictures for RX1 and RX2"): one picture and one
// opacity per receiver, kept in qApp properties by Settings > Display > Appearance > "Spectrum Background Image" and read at paint time
// by the CPU spectrum (SpectrumWidget::PaintBackground) and the OpenGL spectrum (OpenGLSpectrumRenderer::RenderBackgroundImage).
// The picture is scaled to fill the display without stretching it (the part that does not fit is cropped), and drawn above the
// background gradient and below the trace and grid. An empty path means no picture; RX2 never borrows RX1's.
namespace hl2::gui {

struct SpectrumBgImageSetting {
    QString path;
    double opacity = 0.3; // 0..1
};

inline SpectrumBgImageSetting ReadSpectrumBgImageSetting(bool rx2) {
    SpectrumBgImageSetting s;
    s.path = qApp->property(rx2 ? "SpectrumBgImagePathRx2" : "SpectrumBgImagePath").toString();
    const QVariant opacity = qApp->property(rx2 ? "SpectrumBgImageOpacityRx2" : "SpectrumBgImageOpacity");
    // Low power mode (Settings > Display > Rendering): live video wallpapers are not played; still pictures are unaffected.
    if (!s.path.isEmpty() && qApp->property("LowPowerMode").toBool() && VideoBackground::IsVideoFile(s.path)) s.path.clear();
    s.opacity = opacity.isValid() ? std::clamp(opacity.toInt(), 0, 100) / 100.0 : 0.3;
    return s;
}

/// The TX Meters window's TX spectrum has its own picture (Settings > Display > Spectrum Background Image, "TX:"); empty means none.
inline SpectrumBgImageSetting ReadSpectrumBgImageSettingTx() {
    SpectrumBgImageSetting s;
    s.path = qApp->property("SpectrumBgImagePathTx").toString();
    const QVariant opacity = qApp->property("SpectrumBgImageOpacityTx");
    if (!s.path.isEmpty() && qApp->property("LowPowerMode").toBool() && VideoBackground::IsVideoFile(s.path)) s.path.clear();
    s.opacity = opacity.isValid() ? std::clamp(opacity.toInt(), 0, 100) / 100.0 : 0.3;
    return s;
}

/// The part of an image (in image pixels) to show so that it fills `target` completely without being stretched.
inline QRectF CoverSourceRect(const QSizeF& image, const QSizeF& target) {
    if (image.isEmpty() || target.isEmpty()) return QRectF(QPointF(0, 0), image);
    const double imageAspect = image.width() / image.height();
    const double targetAspect = target.width() / target.height();
    if (imageAspect > targetAspect) {   // image is wider than the display: trim the sides
        const double w = image.height() * targetAspect;
        return QRectF((image.width() - w) / 2.0, 0.0, w, image.height());
    }
    const double h = image.width() / targetAspect;   // image is taller: trim top and bottom
    return QRectF(0.0, (image.height() - h) / 2.0, image.width(), h);
}

} // namespace hl2::gui
