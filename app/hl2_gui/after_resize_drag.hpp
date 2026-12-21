#pragma once

// 8 December 2026 (user: "when dragging to resize the graphics corrupt"): resizing a window from code while its edge is being dragged
// fights the drag. This runs the work once the left mouse button has been let go.

#include <functional>
#include <utility>

#include <QTimer>
#include <QVariant>
#include <QWidget>

#ifdef _WIN32
// Declared here rather than through windows.h, which must not come before the networking headers some of these files include.
extern "C" __declspec(dllimport) short __stdcall GetAsyncKeyState(int);
extern "C" __declspec(dllimport) int __stdcall GetSystemMetrics(int);
#endif

namespace hl2::gui {

inline bool LeftButtonDown() {
#ifdef _WIN32
    // Qt does not see a press on a window's frame, so Windows is asked. (The buttons may be swapped for a left-handed mouse.)
    return (GetAsyncKeyState(GetSystemMetrics(23 /* buttons swapped */) ? 0x02 : 0x01) & 0x8000) != 0;
#else
    return false;
#endif
}

/// Runs `work` soon, but not while the button is down. Asking again before it has run does nothing.
inline void AfterResizeDrag(QWidget* widget, std::function<void()> work) {
    if (widget->property("resizeWorkPending").toBool()) return;
    widget->setProperty("resizeWorkPending", true);
    auto* timer = new QTimer(widget);
    timer->setInterval(40);
    QObject::connect(timer, &QTimer::timeout, widget, [widget, timer, work = std::move(work)] {
        if (LeftButtonDown()) return;
        timer->stop();
        timer->deleteLater();
        widget->setProperty("resizeWorkPending", false);
        work();
    });
    timer->start();
}

} // namespace hl2::gui
