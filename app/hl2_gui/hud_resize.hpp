#pragma once

#include <functional>

#include <QPoint>
#include <QSize>
#include <QWidget>

class QMouseEvent;
class QPaintEvent;

// Resizing a HUD by its corner grip (2026-11-29, user: "the whole sizing for the huds is not user friendly"). One gesture: the grip is
// dragged and the whole HUD - text, buttons, meters and width - grows or shrinks together. Double-click puts back the HUD's own default.
namespace hl2::gui {

// What the saved values may be (Size also scales an own-window group; Width is a HUD's only).
inline constexpr int kHudMinSizePercent = 50;
inline constexpr int kHudMaxSizePercent = 400;
inline constexpr int kHudMinWidthPx = 140;
inline constexpr int kHudMaxWidthPx = 3000;   // the widest default (700 px) at 400 %, with a little over

struct HudScale {
    int sizePercent = 100;
    int widthPx = 280;
    double factor = 1.0;   // what both were multiplied by, compared with where the drag began
};

/// The HUD after its grip has been dragged by `drag` from where it was pressed. `start` is the Size and Width then, `startPx` the HUD's
/// size on screen then and `maxPx` the most room there is for it. Size and Width keep their proportion; the drag is measured along the
/// HUD's diagonal. It stops where either value reaches its limit, and does not grow beyond `maxPx` (a HUD already larger can shrink).
[[nodiscard]] HudScale ScaledHud(HudScale start, QSize startPx, QPoint drag, QSize maxPx);

/// Brings every layout inside `root` up to date, the innermost first. Without this a HUD asked for its size straight after its items
/// have been restyled answers with the items' old heights, and is left with a gap.
void ActivateHudLayouts(QWidget* root);

/// The grip itself, a child of the HUD window kept in its bottom-right corner. It takes the mouse so that dragging it never moves the HUD.
class HudResizeGrip : public QWidget {
public:
    static constexpr int kSidePx = 18;
    static constexpr int kDragStartPx = 3;   // a press that moves less than this (each half of a double-click) changes nothing

    struct Hooks {
        std::function<void()> pressed;
        std::function<void(QPoint drag)> dragged;     // from the press, in screen pixels
        std::function<void(bool moved)> released;
        std::function<void()> reset;                  // double-click
    };

    HudResizeGrip(Hooks hooks, QWidget* parent);

    [[nodiscard]] bool Dragging() const { return _pressed; }
    /// Ends a press whose release will never come (the HUD was hidden under the mouse).
    void Finish();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    Hooks _hooks;
    QPoint _from;
    bool _pressed = false;
    bool _moved = false;
};

} // namespace hl2::gui
