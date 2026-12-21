#include "logo_window.hpp"

#include <QAction>
#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QSettings>
#include <QWheelEvent>

#include <algorithm>

#include "window_placement.hpp"

namespace hl2::gui {

LogoWindow::LogoWindow(QWidget* parent) : QWidget(parent, Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setWindowTitle("Transmission One SDR Logo");
    setCursor(Qt::SizeAllCursor);
}

bool LogoWindow::SetImagePath(const QString& path) {
    QPixmap pm;
    if (!path.isEmpty()) pm.load(path);
    _source = pm;
    Rescale();
    if (_source.isNull()) hide();
    else if (_wantVisible) show();
    return !_source.isNull();
}

void LogoWindow::SetScalePercent(int percent) {
    percent = std::clamp(percent, 5, 400);
    if (percent == _scalePercent) return;
    _scalePercent = percent;
    Rescale();
}

void LogoWindow::SetOpacityPercent(int percent) {
    _opacityPercent = std::clamp(percent, 5, 100);
    update();
}

void LogoWindow::SetAlwaysOnTop(bool onTop) {
    if (onTop == _onTop) return;
    _onTop = onTop;
    const bool wasVisible = isVisible();
    setWindowFlag(Qt::WindowStaysOnTopHint, onTop); // changing a window flag hides the window; re-show below
    if (wasVisible) show();
}

void LogoWindow::SetLocked(bool locked) {
    _locked = locked;
    setAttribute(Qt::WA_TransparentForMouseEvents, locked);
    setCursor(locked ? Qt::ArrowCursor : Qt::SizeAllCursor);
}

void LogoWindow::SetLogoVisible(bool visible) {
    _wantVisible = visible;
    if (visible && !_source.isNull()) {
        if (!_positionRestored) RestorePosition();
        show();
    } else {
        hide();
    }
}

void LogoWindow::Rescale() {
    if (_source.isNull()) {
        _scaled = QPixmap();
        return;
    }
    const qreal dpr = devicePixelRatioF();
    const QSize logical = (_source.size() / _source.devicePixelRatio()) * _scalePercent / 100;
    const QSize target(std::max(8, logical.width()), std::max(8, logical.height()));
    _scaled = _source.scaled(target * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    _scaled.setDevicePixelRatio(dpr);
    resize(target);
    update();
}

void LogoWindow::RestorePosition() {
    _positionRestored = true;
    QSettings s;
    QPoint pos;
    if (s.contains("logo/x") && s.contains("logo/y")) {
        pos = QPoint(s.value("logo/x").toInt(), s.value("logo/y").toInt());
    } else if (QScreen* screen = QGuiApplication::primaryScreen()) {
        pos = QPoint(screen->availableGeometry().right() - width() - 40, screen->availableGeometry().top() + 40);
    }
    move(pos);
    // "This monitor only" (2026-09-22, user ask) - was "any connected screen", which left a position saved on a
    // secondary monitor untouched even though the primary one was specifically what was asked for.
    hl2::gui::KeepOnAScreen(this);
}

void LogoWindow::SavePosition() const {
    QSettings s;
    s.setValue("logo/x", x());
    s.setValue("logo/y", y());
}

void LogoWindow::paintEvent(QPaintEvent*) {
    if (_scaled.isNull()) return;
    QPainter p(this);
    p.setOpacity(_opacityPercent / 100.0);
    p.drawPixmap(0, 0, _scaled);
}

void LogoWindow::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    _dragging = true;
    _dragOffset = e->globalPosition().toPoint() - frameGeometry().topLeft();
}

void LogoWindow::mouseMoveEvent(QMouseEvent* e) {
    if (_dragging) move(e->globalPosition().toPoint() - _dragOffset);
}

void LogoWindow::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !_dragging) return;
    _dragging = false;
    SavePosition();
}

void LogoWindow::wheelEvent(QWheelEvent* e) {
    if (!(e->modifiers() & Qt::ControlModifier)) {
        e->ignore();
        return;
    }
    const int step = e->angleDelta().y() > 0 ? 5 : -5;
    const int next = std::clamp(_scalePercent + step, 5, 400);
    if (next == _scalePercent) return;
    SetScalePercent(next);
    SavePosition();
    emit ScalePercentChanged(next);
}

void LogoWindow::contextMenuEvent(QContextMenuEvent* e) {
    QMenu menu(this);
    QAction* lock = menu.addAction("Lock in place (click-through)");
    lock->setCheckable(true);
    lock->setChecked(_locked);
    QAction* hideAct = menu.addAction("Hide logo");
    QAction* chosen = menu.exec(e->globalPos());
    if (chosen == lock) emit LockedChanged(!_locked);
    else if (chosen == hideAct) emit HideRequested();
}

} // namespace hl2::gui
