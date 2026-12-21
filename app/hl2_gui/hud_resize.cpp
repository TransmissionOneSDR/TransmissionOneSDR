#include "hud_resize.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QLayout>
#include <QMouseEvent>
#include <QPainter>

namespace hl2::gui {

HudScale ScaledHud(HudScale start, QSize startPx, QPoint drag, QSize maxPx) {
    const double size = std::max(1, start.sizePercent);
    const double width = std::max(1, start.widthPx);
    const double w = std::max(1, startPx.width());
    const double h = std::max(1, startPx.height());
    const double wanted = 1.0 + (drag.x() * w + drag.y() * h) / (w * w + h * h);

    // A value already outside its limits (set by an older version) does not make the HUD jump: 1.0 is always allowed.
    const double lowest = std::min(1.0, std::max(kHudMinSizePercent / size, kHudMinWidthPx / width));
    double highest = std::min(kHudMaxSizePercent / size, kHudMaxWidthPx / width);
    if (maxPx.width() > 0 && maxPx.height() > 0) highest = std::min({highest, maxPx.width() / w, maxPx.height() / h});
    highest = std::max(1.0, highest);

    HudScale out;
    out.factor = std::clamp(wanted, lowest, highest);
    out.sizePercent = static_cast<int>(std::lround(size * out.factor));
    out.widthPx = static_cast<int>(std::lround(width * out.factor));
    return out;
}

void ActivateHudLayouts(QWidget* root) {
    if (!root) return;
    const QList<QWidget*> children = root->findChildren<QWidget*>();   // parents before their children
    for (auto it = children.crbegin(); it != children.crend(); ++it) {
        if (QLayout* layout = (*it)->layout()) {
            layout->invalidate();
            layout->activate();
            (*it)->updateGeometry();
        }
    }
    if (QLayout* layout = root->layout()) {
        layout->invalidate();
        layout->activate();
    }
}

HudResizeGrip::HudResizeGrip(Hooks hooks, QWidget* parent) : QWidget(parent), _hooks(std::move(hooks)) {
    setFixedSize(kSidePx, kSidePx);
    setCursor(Qt::SizeFDiagCursor);
    setAttribute(Qt::WA_TranslucentBackground);
    setStyleSheet("QToolTip { background: #1c1e23; color: #c7c9d1; border: 1px solid #26282d; padding: 4px 8px; }");
    setToolTip("<qt>Drag to make this HUD bigger or smaller. Double-click to put back its usual size.</qt>");
}

void HudResizeGrip::paintEvent(QPaintEvent*) {
    QPainter p(this);
    // A faint patch so the whole square takes the mouse on a see-through window, then three diagonal lines, dark under light so they
    // show on any background.
    p.fillRect(rect(), QColor(0, 0, 0, 60));
    p.setRenderHint(QPainter::Antialiasing);
    for (const auto& [colour, offset] : {std::pair{QColor(0, 0, 0, 200), 1}, std::pair{QColor(232, 244, 255, 230), 0}}) {
        p.setPen(QPen(colour, 1.6));
        for (const int d : {4, 9, 14}) p.drawLine(QPointF(width() - d + offset, height() - 2 + offset), QPointF(width() - 2 + offset, height() - d + offset));
    }
}

void HudResizeGrip::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        event->ignore();   // a right-click opens the HUD's menu as usual
        return;
    }
    _pressed = true;
    _moved = false;
    _from = event->globalPosition().toPoint();
    if (_hooks.pressed) _hooks.pressed();
    event->accept();
}

void HudResizeGrip::mouseMoveEvent(QMouseEvent* event) {
    event->accept();
    if (!_pressed) return;
    const QPoint drag = event->globalPosition().toPoint() - _from;
    if (!_moved && drag.manhattanLength() < kDragStartPx) return;
    _moved = true;
    if (_hooks.dragged) _hooks.dragged(drag);
}

void HudResizeGrip::mouseReleaseEvent(QMouseEvent* event) {
    event->accept();
    if (event->button() == Qt::LeftButton) Finish();
}

void HudResizeGrip::Finish() {
    if (!_pressed) return;
    _pressed = false;
    if (_hooks.released) _hooks.released(_moved);
}

void HudResizeGrip::mouseDoubleClickEvent(QMouseEvent* event) {
    event->accept();
    if (event->button() == Qt::LeftButton && _hooks.reset) _hooks.reset();
}

} // namespace hl2::gui
