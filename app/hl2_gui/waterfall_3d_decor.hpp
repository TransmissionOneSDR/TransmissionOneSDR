#pragma once

// What a 3D waterfall view has in common with the flat one (2026-11-26): dragging it slides its level range. Also the holographic
// view's side-wall figures. Kept out of the two 3D widgets so one piece serves both.

#include <functional>
#include <optional>

#include <QObject>
#include <QColor>
#include <QPoint>

#include "waterfall_3d_render_utils.hpp"

class QWidget;

namespace hl2::gui {

/// Where the terrain's far edge is, as a part of the view's height from the top, for this camera.
[[nodiscard]] double Waterfall3DFarEdgeTop(Waterfall3DCamera camera, double aspect);

/// The holographic floor's far edge in clip space (-1 bottom .. 1 top): the camera's, but never so high that tall signals at the back
/// would be cut off.
[[nodiscard]] float HologramHorizonY(Waterfall3DCamera camera, double aspect);

/// What the holographic view's side-wall figures are worked out from.
struct HologramScale {
    float minDb = 0.0f;
    float maxDb = 0.0f;
    float floorLift = 0.0f;
    float heightScale = 0.0f;
    QRgb colour = 0xffd7dcf0;   // the figures: a light shade of the receiver's accent colour
    bool operator==(const HologramScale&) const = default;
};

class Waterfall3DDecor : public QObject {
public:
    /// `drag` gets the same calls as the flat waterfall's ScaleDragged signal. The object belongs to `view`.
    Waterfall3DDecor(QWidget* view, std::function<void(int dyPixels, bool begin)> drag);

    /// The dB figures on the holographic view's two side walls; nothing for the other styles.
    void SetHologramScale(const std::optional<HologramScale>& scale);
    [[nodiscard]] QWidget* ScaleLayer() const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    class Scale;
    QWidget* _view;
    Scale* _scale = nullptr;
    std::function<void(int, bool)> _drag;
    QPoint _press;
    bool _pressed = false;
    bool _dragging = false;
};

} // namespace hl2::gui
