#pragma once

#include <algorithm>
#include <memory>

#include <QApplication>
#include <QDockWidget>
#include <QEvent>
#include <QGuiApplication>
#include <QLayout>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QRegion>
#include <QScreen>
#include <QSettings>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariant>
#include <QWidget>

// Window placement. On 2026-09-22 (user: "make the app and all other windows open on this monitor only") every window was pulled onto the PRIMARY screen. On 2026-11-22 (user: every
// panel, HUD, RX window and logbook must reopen "in the same place and screens") that rule was lifted: each window keeps the screen it was on, and is moved only when that screen is no
// longer connected (a monitor unplugged, a laptop undocked) - then it lands near the top-left of the primary screen. Every window persists its own position (a full
// restoreGeometry() blob, or EnableAutoHeight's x/y-only scheme - see auto_height_window.hpp), and a restored position is a position on the whole desktop, so it already names the screen.
namespace hl2::gui {

/// Leaves `window` where it is when all of it is on the connected screens. A window hanging off an edge is moved (not resized) fully onto
/// the screen that shows most of it (user, 2026-12-08: "windows are opening off screen"); one that no screen shows moves near the primary
/// screen's top-left. Call this AFTER restoring a window's position, before show(). Safe to call on a window that was never positioned.
inline void KeepOnAScreen(QWidget* window) {
    QScreen* primary = QGuiApplication::primaryScreen();
    if (!primary || !window) return;
    const QRect current(window->pos(), window->frameGeometry().size());
    const QRect titleStrip(current.left(), current.top(), current.width(), std::min(current.height(), 40));   // the part that has to stay reachable to be dragged
    const QScreen* best = nullptr;
    qint64 bestArea = 0;
    QRegion outside(current.adjusted(12, 12, -12, -12));   // (Windows' invisible borders may hang over an edge)
    for (const QScreen* screen : QGuiApplication::screens()) {
        outside -= screen->availableGeometry();
        const QRect strip = screen->availableGeometry().intersected(titleStrip);
        if (strip.width() < 60 || strip.height() < 20) continue;
        const QRect shown = screen->availableGeometry().intersected(current);
        const qint64 area = static_cast<qint64>(shown.width()) * shown.height();
        if (area > bestArea) { bestArea = area; best = screen; }
    }
    if (best) {
        if (outside.isEmpty()) return;   // all of it is visible: exactly where it was
        const QRect room = best->availableGeometry();
        window->move(std::clamp(current.left(), room.left(), std::max(room.left(), room.right() - current.width() + 1)),
                     std::clamp(current.top(), room.top(), std::max(room.top(), room.bottom() - current.height() + 1)));
        return;
    }
    // On no connected screen (its monitor is gone, or it was never validly placed): near the primary screen's top-left, nudged in from the edge.
    const QRect avail = primary->availableGeometry();
    QPoint pos = avail.topLeft() + QPoint(40, 40);
    // Keep it fully on-screen even if it's a large window and the primary display is small.
    if (pos.x() + current.width() > avail.right()) pos.setX(std::max(avail.left(), avail.right() - current.width()));
    if (pos.y() + current.height() > avail.bottom()) pos.setY(std::max(avail.top(), avail.bottom() - current.height()));
    window->move(pos);
}

/// For a window that has no position memory of its own: restores its saved geometry (QSettings key `key`) and saves it again whenever the window is hidden or closed - the screen it
/// is on included - so it reopens in the same place on the same screen. Call once, after the window is built and before its first show().
class PlacementMemory : public QObject {
public:
    PlacementMemory(QWidget* window, QString key) : QObject(window), _window(window), _key(std::move(key)) { window->installEventFilter(this); }
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == _window && (event->type() == QEvent::Hide || event->type() == QEvent::Close) && !_window->isMinimized()) {
            QSettings().setValue(_key, _window->saveGeometry());
        }
        return false;
    }

private:
    QWidget* _window;
    QString _key;
};

inline void RememberPlacement(QWidget* window, const QString& key) {
    if (!window) return;
    QSettings settings;
    if (settings.contains(key)) window->restoreGeometry(settings.value(key).toByteArray());
    KeepOnAScreen(window);
    new PlacementMemory(window, key);
}

// Following the display setup, 2026-11-02 (user, new 4K monitor at 125-150 percent Windows scaling: "our app needs to be able to
// read the windows scaling etc and follow it"). A window's saved size is in logical pixels, so after a change of monitor or of
// the Windows scaling it no longer covers the same part of the screen (a window saved on a 1920x1080 screen is a small corner of a
// 4K one). The usable area of the primary screen (logical size) is saved with the window; at the next start, and while the app is
// running whenever the usable area changes, an unmaximised window is scaled by the old-to-new ratio, so it takes the same share
// of the screen, and kept on-screen. A maximised window is left to Qt, which keeps it maximised.
inline QString ScreenFingerprint() {
    const QScreen* primary = QGuiApplication::primaryScreen();
    if (!primary) return {};
    const QRect avail = primary->availableGeometry();
    return QString("%1x%2").arg(avail.width()).arg(avail.height());
}

/// Saves the current screen set-up under `key`; call with the window's geometry when it is saved.
inline void SaveScreenFingerprint(QSettings& settings, const QString& key) { settings.setValue(key, ScreenFingerprint()); }

inline QSize ParseFingerprint(const QString& text) {
    const QStringList parts = text.split('x');
    if (parts.size() != 2) return {};
    bool okW = false, okH = false;
    const int w = parts[0].toInt(&okW), h = parts[1].toInt(&okH);
    return (okW && okH && w > 0 && h > 0) ? QSize(w, h) : QSize();
}

/// Rescales and re-places `window` from the screen area it was laid out for (`oldAvail`, logical size; empty = unknown) to the
/// primary screen's current usable area. Never leaves it larger than the screen or off it.
inline void FitWindowToScreen(QWidget* window, const QSize& oldAvail) {
    QScreen* primary = QGuiApplication::primaryScreen();
    if (!primary || !window || window->isMaximized() || window->isFullScreen()) return;
    QScreen* own = window->screen() ? window->screen() : primary;
    const QRect avail = own->availableGeometry();   // (a window on another screen is fitted to THAT screen: it is never pulled onto the primary one)
    const QSize scaleFrom = own == primary ? oldAvail : QSize();   // the saved size is the primary screen's: only windows on it are scaled by the old-to-new ratio
    QRect frame(window->pos(), window->frameGeometry().size());
    if (scaleFrom.isValid() && scaleFrom != avail.size()) {
        const double sx = static_cast<double>(avail.width()) / scaleFrom.width();
        const double sy = static_cast<double>(avail.height()) / scaleFrom.height();
        frame = QRect(avail.left() + static_cast<int>((frame.left() - avail.left()) * sx),
                      avail.top() + static_cast<int>((frame.top() - avail.top()) * sy),
                      static_cast<int>(frame.width() * sx), static_cast<int>(frame.height() * sy));
    }
    frame.setWidth(std::min(frame.width(), avail.width()));
    frame.setHeight(std::min(frame.height(), avail.height()));
    frame.moveLeft(std::clamp(frame.left(), avail.left(), avail.right() - frame.width() + 1));
    frame.moveTop(std::clamp(frame.top(), avail.top(), avail.bottom() - frame.height() + 1));
    // (frameGeometry includes the title bar and borders; setGeometry wants the client area.)
    const QSize extra = window->frameGeometry().size() - window->geometry().size();
    window->setGeometry(frame.left() + (window->geometry().left() - window->frameGeometry().left()),
                        frame.top() + (window->geometry().top() - window->frameGeometry().top()),
                        std::max(1, frame.width() - extra.width()), std::max(1, frame.height() - extra.height()));
}

/// Call after restoring the window's geometry: fits it to this screen set-up, comparing with the one saved under `key`.
inline void FitWindowToSavedScreen(QWidget* window, QSettings& settings, const QString& key) {
    FitWindowToScreen(window, ParseFingerprint(settings.value(key).toString()));
}

/// Where a bar-shaped window's inside area goes at the bottom of a screen's usable area (above the taskbar): centred and `width` wide,
/// or the whole width when `width` is 0. A size the screen cannot hold is cut to it.
inline QRect BottomBarGeometry(const QRect& available, int height, int width = 0) {
    const int fitted = std::clamp(height, 1, std::max(1, available.height()));
    const int across = width > 0 ? std::min(width, available.width()) : available.width();
    return QRect(available.left() + (available.width() - across) / 2, available.top() + available.height() - fitted, across, fitted);
}

/// True when a receiver (or any panel) is docked inside the window, so it is not just a bar of controls.
inline bool HasDockedPanel(const QWidget* window) {
    for (const QDockWidget* dock : window->findChildren<QDockWidget*>(Qt::FindDirectChildrenOnly))
        if (!dock->isFloating() && !dock->isHidden()) return true;
    return false;
}

/// The main window while its panels float (user, 2026-12-11): at the bottom of the MAIN screen and only as big as its controls need.
/// Left alone while a panel is docked inside it (it would be squashed). The inside area is what is placed, so Windows' invisible
/// bottom border falls outside the screen and the visible window sits flush.
inline void FitBarToScreenBottom(QWidget* window) {
    if (!window || window->isMinimized() || HasDockedPanel(window)) return;
    const QScreen* screen = QGuiApplication::primaryScreen();
    if (!screen) return;
    if (window->isMaximized() || window->isFullScreen()) window->showNormal();
    if (window->layout()) window->layout()->activate();   // sizes as they are now, e.g. just after the status row went away
    const QSize smallest = window->minimumSizeHint();
    window->setGeometry(BottomBarGeometry(screen->availableGeometry(), smallest.height(),
                                          std::max(smallest.width(), window->sizeHint().width())));
}

/// The other windows follow the display set-up too, 2026-11-02 (user: all the floating windows and the RX1/RX2 docks, not only the
/// main window). Each ordinary top-level window (floating docks included; HUDs, tool tips, fixed-size windows and the main
/// window itself excluded) remembers the usable screen size it was last fitted for. When it is shown, or while it is visible when
/// the screen changes, a window fitted for another size is scaled by the old-to-new ratio and kept on-screen (FitWindowToScreen);
/// a window never fitted before counts as laid out for the size saved with the main window at start-up.
class ScreenFitter : public QObject {
public:
    ScreenFitter(QWidget* mainWindow, const QSize& startupAvail) : QObject(mainWindow), _main(mainWindow), _startup(startupAvail) {
        Instance() = this;
        qApp->installEventFilter(this);
    }
    ~ScreenFitter() override {
        if (Instance() == this) Instance() = nullptr;
    }

    /// Called when the primary screen's usable area changed: fits every visible window now (hidden ones are fitted when shown).
    static void RefitAll() {
        if (!Instance()) return;
        for (QWidget* w : QApplication::topLevelWidgets())
            if (w->isVisible() && Instance()->Eligible(w)) Instance()->Fit(w);
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Show && watched->isWidgetType()) {
            QWidget* w = static_cast<QWidget*>(watched);
            if (Eligible(w)) {
                // After the window has its final geometry (restoreGeometry / dock floating happen around the show).
                QTimer::singleShot(0, this, [this, p = QPointer<QWidget>(w)] {
                    if (p && p->isVisible()) Fit(p);
                });
            }
        }
        return false;
    }

private:
    static ScreenFitter*& Instance() {
        static ScreenFitter* instance = nullptr;
        return instance;
    }

    [[nodiscard]] bool Eligible(const QWidget* w) const {
        if (!w || w == _main || !w->isWindow() || w->isMaximized() || w->isFullScreen()) return false;
        if (w->minimumSize() == w->maximumSize()) return false; // fixed size: nothing to scale
        if (qobject_cast<const QDockWidget*>(w)) return true;
        const Qt::WindowType type = w->windowType();
        if (type != Qt::Window && type != Qt::Dialog) return false; // tool windows (HUDs), pop-ups, tool tips, splash
        return !(w->windowFlags() & Qt::FramelessWindowHint);
    }

    void Fit(QWidget* w) {
        const QScreen* primary = QGuiApplication::primaryScreen();
        if (!primary) return;
        const QSize now = primary->availableGeometry().size();
        const QVariant stored = w->property("hl2FittedFor");
        const QSize from = stored.isValid() ? stored.toSize() : _startup;
        const bool changed = from.isValid() && from != now;
        const QSize frame = w->frameGeometry().size();
        if (changed || frame.width() > now.width() || frame.height() > now.height()) FitWindowToScreen(w, changed ? from : QSize());
        w->setProperty("hl2FittedFor", now);
        KeepOnAScreen(w);   // now that its frame is known, nothing is left hanging off the screen
    }

    QWidget* _main;
    QSize _startup;
};

/// While the app runs: when the primary screen's usable area changes (Windows scaling or resolution changed, a monitor was
/// plugged in or removed, the taskbar moved), the window follows it the same way. Call once, from the window's constructor.
inline void FollowScreenChanges(QWidget* window) {
    auto last = std::make_shared<QSize>(QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->availableGeometry().size() : QSize());
    const auto refit = [window, last] {
        const QScreen* primary = QGuiApplication::primaryScreen();
        if (!primary) return;
        const QSize now = primary->availableGeometry().size();
        if (now == *last) return;
        const QSize before = *last;
        *last = now;
        FitWindowToScreen(window, before);
        ScreenFitter::RefitAll();
    };
    const auto watch = [window, refit](QScreen* screen) {
        QObject::connect(screen, &QScreen::availableGeometryChanged, window, refit);
        QObject::connect(screen, &QScreen::geometryChanged, window, refit);
    };
    for (QScreen* screen : QGuiApplication::screens()) watch(screen);
    QObject::connect(qGuiApp, &QGuiApplication::screenAdded, window, watch);
    QObject::connect(qGuiApp, &QGuiApplication::primaryScreenChanged, window, [refit](QScreen*) { refit(); });
}

} // namespace hl2::gui
