// Display-monitor mode (2026-09-26). User: while the radio is driven from the touch console on one screen, a second monitor should show
// RX1 and RX2 spectrum + waterfall and the TX/RX meters, with no buttons. See MainWindow::SetDisplayMonitorMode (main_window.hpp).

#include <algorithm>

#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QGuiApplication>
#include <QMargins>
#include <QRect>
#include <QScreen>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
#include <QWidget>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN   // the networking library must be the first to bring in Winsock
#endif
#include <windows.h>
#endif

#include "camera_window.hpp"
#include "hud_suspend.hpp"
#include "main_window.hpp"
#include "rx1_window.hpp"
#include "rx2_window.hpp"
#include "rx_meters_window.hpp"
#include "touch_console_window.hpp"
#include "tx_meters_window.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

namespace {
// Puts a top-level window's outer frame (title bar and borders included) at `frame`. setGeometry() positions the client area, so the
// frame's thickness is measured from the window as it currently is; a window that has never been shown has none yet.
void PlaceFrame(QWidget* window, const QRect& frame) {
    if (!window) return;
    const QMargins frameMargins(window->geometry().left() - window->frameGeometry().left(),
                                window->geometry().top() - window->frameGeometry().top(),
                                window->frameGeometry().right() - window->geometry().right(),
                                window->frameGeometry().bottom() - window->geometry().bottom());
    window->setGeometry(frame.adjusted(frameMargins.left(), frameMargins.top(), -frameMargins.right(), -frameMargins.bottom()));
}

QScreen* ScreenOf(const QWidget* window) {
    return window ? window->screen() : nullptr;
}
} // namespace

void MainWindow::SetUpControlBar() {
    for (QDockWidget* dock : {static_cast<QDockWidget*>(_rx1Window.get()), static_cast<QDockWidget*>(_rx2Window.get())}) {
        connect(dock, &QDockWidget::topLevelChanged, this, [this] { ScheduleControlBarFit(); });
        connect(dock, &QDockWidget::visibilityChanged, this, [this] { ScheduleControlBarFit(); });
    }
    if (QScreen* primary = QGuiApplication::primaryScreen())
        connect(primary, &QScreen::availableGeometryChanged, this, [this] { ScheduleControlBarFit(); });
    connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, [this] { ScheduleControlBarFit(); });
    connect(statusBar(), &QStatusBar::messageChanged, this, [this] { UpdateStatusRow(); });
    UpdateStatusRow();
    ScheduleControlBarFit();
}

void MainWindow::UpdateStatusRow() {
    // The banner's own hidden flag, not isVisible(): inside a hidden status row it is never "visible".
    const bool needed = !statusBar()->currentMessage().isEmpty() || (_remoteBannerLabel && !_remoteBannerLabel->isHidden());
    if (needed == !statusBar()->isHidden()) return;
    statusBar()->setVisible(needed);
    ScheduleControlBarFit();
}

void MainWindow::ScheduleControlBarFit() {
    QTimer::singleShot(0, this, [this] { FitControlBar(); });
}

void MainWindow::FitControlBar() {
    // Console performance mode places the bar itself.
    if (_consolePerformance || !isVisible() || isMinimized()) return;
    if (HasDockedPanel(this)) {
        // A receiver has just been docked into what was a small bar: give it the whole screen.
        if (_controlBarShaped) {
            _controlBarShaped = false;
            showMaximized();
        }
        return;
    }
    _controlBarShaped = true;
    FitBarToScreenBottom(this);
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && _windowLayoutRestored) ScheduleControlBarFit();
}

bool MainWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result) {
#ifdef Q_OS_WIN
    // The end of a drag or resize with the mouse: the bar goes back to its place.
    if (_windowLayoutRestored && static_cast<MSG*>(message)->message == WM_EXITSIZEMOVE) ScheduleControlBarFit();
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

void MainWindow::SetConsolePerformanceMode(bool on) {
    if (on == _consolePerformance) return;
    QWidget* console = _touchConsoleWindow.get();

    if (on) {
        if (!console || !console->isVisible()) return;   // never leave the operator without the console
        SetDisplayMonitorMode(false);
        QScreen* screen = ScreenOf(console);
        if (!screen) screen = QGuiApplication::primaryScreen();
        if (!screen) return;

        _consolePerformance = true;
        UpdateHudSuspension();            // HUDs and captions stay off
        SetMeterWindowsAway(true);        // so do meter windows, which otherwise reopen themselves

        _consolePerformanceHidden.clear();
        for (QWidget* window : QApplication::topLevelWidgets()) {
            if (window == this || window == console || !window->isVisible()) continue;
            // Menus and tool tips close by themselves; hiding a dialog that is waiting for an answer would answer it; a hidden
            // camera panel switches the camera off, which would take it out of a live stream.
            if (window->windowType() == Qt::Popup || window->windowType() == Qt::ToolTip || window->isModal()) continue;
            if (dynamic_cast<CameraWindow*>(window)) continue;
            _consolePerformanceHidden.append(window);
        }
        for (QDockWidget* dock : findChildren<QDockWidget*>(Qt::FindDirectChildrenOnly))
            if (!dock->isFloating() && !dock->isHidden()) _consolePerformanceHidden.append(dock);   // docked: the bar is the bar again
        for (const QPointer<QWidget>& window : _consolePerformanceHidden)
            if (window) window->hide();

        // The control bar along the bottom of the console's screen, the console filling the rest above it.
        _consolePerformanceMainGeometry = saveGeometry();
        _consolePerformanceConsoleFullScreen = console->isFullScreen();
        _consolePerformanceConsoleGeometry = console->saveGeometry();
        if (isMinimized() || isMaximized() || isFullScreen()) showNormal();
        const QRect area = screen->availableGeometry();
        setGeometry(BottomBarGeometry(area, minimumSizeHint().height()));
        if (console->isFullScreen() || console->isMaximized()) console->showNormal();
        QRect above = area;
        above.setBottom(std::max(area.top() + 200, frameGeometry().top() - 1));
        PlaceFrame(console, above);
        raise();
        console->raise();
        console->activateWindow();
        return;
    }

    _consolePerformance = false;
    SetMeterWindowsAway(false);
    UpdateHudSuspension();
    for (const QPointer<QWidget>& window : _consolePerformanceHidden)
        if (window) window->show();
    _consolePerformanceHidden.clear();
    restoreGeometry(_consolePerformanceMainGeometry);
    ScheduleControlBarFit();
    if (console) {
        console->restoreGeometry(_consolePerformanceConsoleGeometry);
        // Closing the console saves its position first: put the real one back.
        if (!_consolePerformanceConsoleFullScreen) QSettings().setValue("touchConsoleWindow/geometry", _consolePerformanceConsoleGeometry);
        if (console->isVisible()) {
            if (_consolePerformanceConsoleFullScreen) console->showFullScreen();
            console->raise();
            console->activateWindow();
        }
    }
}

void MainWindow::SetDisplayMonitorMode(bool on) {
    if (on == _displayMode) return;
    if (on) SetConsolePerformanceMode(false);   // display mode needs the other windows back
    _displayMode = on;
    if (_displayModeAction) _displayModeAction->setChecked(on);

    if (!on) {
        // Put every window back where it was and every control visible again.
        _rx1Window->SetDisplayOnly(false);
        _rx2Window->SetDisplayOnly(false);
        if (_rx1Window->isFloating() && _displayModeSaved.rx1.isValid()) _rx1Window->setGeometry(_displayModeSaved.rx1);
        if (_rx2Window->isFloating() && _displayModeSaved.rx2.isValid()) _rx2Window->setGeometry(_displayModeSaved.rx2);
        if (_txMetersWindow) {
            if (_displayModeSaved.txMeters.isValid()) _txMetersWindow->setGeometry(_displayModeSaved.txMeters);
            if (!_displayModeSaved.txMetersWasVisible) _txMetersWindow->hide();
        }
        if (_rxMetersWindow) {
            if (_displayModeSaved.rxMeters.isValid()) _rxMetersWindow->setGeometry(_displayModeSaved.rxMeters);
            if (!_displayModeSaved.rxMetersWasVisible) _rxMetersWindow->hide();
        }
        statusBar()->showMessage("Display monitor mode off.", 4000);
        return;
    }

    // Remember what to put back.
    _displayModeSaved = DisplayModeSaved{};
    _displayModeSaved.rx1 = _rx1Window->geometry();
    _displayModeSaved.rx2 = _rx2Window->geometry();
    _displayModeSaved.txMetersWasVisible = _txMetersWindow && _txMetersWindow->isVisible();
    _displayModeSaved.rxMetersWasVisible = _rxMetersWindow && _rxMetersWindow->isVisible();
    if (_txMetersWindow) _displayModeSaved.txMeters = _txMetersWindow->geometry();
    if (_rxMetersWindow) _displayModeSaved.rxMeters = _rxMetersWindow->geometry();

    _rx1Window->SetDisplayOnly(true);
    _rx2Window->SetDisplayOnly(true);
    ShowTxMetersWindow();
    ShowRxMetersWindow();

    // Which monitor: the one that is not showing the touch console. With one monitor, or no touch console open, the monitor RX1 is
    // already on (when it is a floating window) or this window's own.
    QScreen* target = nullptr;
    if (_touchConsoleWindow && _touchConsoleWindow->isVisible()) {
        QScreen* touchScreen = ScreenOf(_touchConsoleWindow.get());
        for (QScreen* screen : QGuiApplication::screens()) {
            if (screen != touchScreen) {
                target = screen;
                break;
            }
        }
    }
    if (!target && _rx1Window->isFloating()) target = ScreenOf(_rx1Window.get());
    if (!target) target = ScreenOf(this);
    if (!target) target = QGuiApplication::primaryScreen();

    // Only floating windows can be moved (docked ones live inside the main window, and re-docking live is what crashes).
    const bool rx2Shown = _rx2Window->isVisible();
    const QRect area = target->availableGeometry();
    const bool landscape = area.width() >= area.height();
    constexpr int kMeterShare = 24; // percent of the screen given to the meter windows
    QRect displays = area;
    QRect meters = area;
    if (landscape) {
        const int meterWidth = std::max(320, area.width() * kMeterShare / 100);
        displays.setRight(area.right() - meterWidth);
        meters.setLeft(area.right() - meterWidth + 1);
    } else {
        const int meterHeight = std::max(260, area.height() * kMeterShare / 100);
        displays.setBottom(area.bottom() - meterHeight);
        meters.setTop(area.bottom() - meterHeight + 1);
    }

    QRect rx1Frame = displays;
    QRect rx2Frame = displays;
    if (rx2Shown) {
        const int half = displays.height() / 2;
        rx1Frame.setHeight(half);
        rx2Frame.setTop(displays.top() + half);
    }
    QRect rxMetersFrame = meters;
    QRect txMetersFrame = meters;
    if (landscape) {
        const int half = meters.height() / 2;
        rxMetersFrame.setHeight(half);
        txMetersFrame.setTop(meters.top() + half);
    } else {
        const int half = meters.width() / 2;
        rxMetersFrame.setWidth(half);
        txMetersFrame.setLeft(meters.left() + half);
    }

    if (_rx1Window->isFloating()) PlaceFrame(_rx1Window.get(), rx1Frame);
    if (rx2Shown && _rx2Window->isFloating()) PlaceFrame(_rx2Window.get(), rx2Frame);
    PlaceFrame(_rxMetersWindow.get(), rxMetersFrame);
    PlaceFrame(_txMetersWindow.get(), txMetersFrame);

    statusBar()->showMessage(_rx1Window->isFloating()
                                 ? "Display monitor mode on."
                                 : "Display monitor mode on. RX1/RX2 are docked in this window, so they were not moved.",
                             8000);
}

} // namespace hl2::gui
