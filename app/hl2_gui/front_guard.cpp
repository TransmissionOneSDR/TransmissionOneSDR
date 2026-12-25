#include "front_guard.hpp"

#include <QApplication>
#include <QDialog>
#include <QMenu>
#include <QSet>
#include <QTimer>

#ifdef _WIN32
#include <qt_windows.h>
#endif

namespace hl2::gui {
namespace {

// Is `upper` above `lower` on the screen?
bool Above(const QWidget* upper, const QWidget* lower) {
#ifdef _WIN32
    const auto wanted = reinterpret_cast<HWND>(upper->internalWinId());
    for (HWND at = GetWindow(reinterpret_cast<HWND>(lower->internalWinId()), GW_HWNDPREV); at; at = GetWindow(at, GW_HWNDPREV)) {
        if (at == wanted) return true;
    }
    return false;
#else
    return upper->windowFlags().testFlag(Qt::WindowStaysOnTopHint) && !lower->windowFlags().testFlag(Qt::WindowStaysOnTopHint);
#endif
}

// Menus, drop-downs, tooltips and questions belong on top.
bool BelongsOnTop(const QWidget* window) {
    const Qt::WindowType type = window->windowType();
    return type == Qt::Popup || type == Qt::ToolTip || window->isModal() || qobject_cast<const QDialog*>(window) || qobject_cast<const QMenu*>(window);
}

// A frameless window laid over a part of `front` and belonging to it: a meter window's live map or web page.
bool PartOf(const QWidget* window, const QWidget* front) {
    if (!window->windowFlags().testFlag(Qt::FramelessWindowHint)) return false;
    for (const QWidget* at = window->parentWidget(); at; at = at->parentWidget()) {
        if (at == front) return true;
    }
    return false;
}

} // namespace

FrontGuard::FrontGuard(QWidget* mainWindow) : QObject(mainWindow), _mainWindow(mainWindow) {
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { Sweep(InUse()); });
    timer->start(100);
}

QList<QWidget*> FrontGuard::InUse() const {
    QList<QWidget*> inUse;
    for (QWidget* window : QApplication::topLevelWidgets()) {
        if (window->isVisible() && (qobject_cast<QMenu*>(window) || window->windowType() == Qt::Popup)) inUse << window;
    }
    // The window being worked in. Frameless ones (HUDs, the logo, a full-screen map) are not windows to keep clear.
    QWidget* active = QApplication::activeWindow();
    if (active && active != _mainWindow && !active->windowFlags().testFlag(Qt::FramelessWindowHint) && !inUse.contains(active)) inUse << active;
    return inUse;
}

void FrontGuard::Sweep(const QList<QWidget*>& inUse) {
    QSet<QWidget*> covering;
    if (!inUse.isEmpty()) {
        for (QWidget* window : QApplication::topLevelWidgets()) {
            if (window == _mainWindow || !window->isVisible() || !window->internalWinId() || BelongsOnTop(window) || inUse.contains(window)) continue;
            for (const QWidget* front : inUse) {
                if (front->isVisible() && front->internalWinId() && !PartOf(window, front) && window->frameGeometry().intersects(front->frameGeometry()) && Above(window, front)) {
                    covering.insert(window);
                    break;
                }
            }
        }
    }
    for (auto it = _hidden.begin(); it != _hidden.end();) {
        if (it->window && covering.contains(it.key())) {
            ++it;
            continue;
        }
        if (it->window) it->window->setWindowOpacity(it->opacity);
        it = _hidden.erase(it);
    }
    for (QWidget* window : covering) {
        const bool known = _hidden.contains(window) && _hidden[window].window;
        if (!known) _hidden[window] = {window, window->windowOpacity()};
        else if (window->windowOpacity() > 0.0) _hidden[window].opacity = window->windowOpacity();   // its own settings were applied again meanwhile
        window->setWindowOpacity(0.0);
    }
}

} // namespace hl2::gui
