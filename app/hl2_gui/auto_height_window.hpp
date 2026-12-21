#pragma once

#include <QEvent>
#include <QGuiApplication>
#include <QLayout>
#include <QScreen>
#include <QScrollArea>
#include <QTimer>
#include <algorithm>
#include <QMainWindow>
#include <QSettings>
#include <QString>
#include <QWidget>

#include "window_placement.hpp"

// Auto-height floating windows, 2026-09-06 (user: "can all the meters
// panels and other pop out windows have an auto height function build
// in") - scoped to the small, fixed-content utility panels (TX/RX
// Meters, Amplifier, ATR-1000 Tuner, Antenna Switch, Controls, CFC
// Config, VFO Favorites, TX Mic Wizard), NOT the windows with a table,
// map, or the spectrum/waterfall display that genuinely benefit from
// manual resizing (Logbook, Maps, Settings, RX1/RX2).
//
// QLayout::SetMinAndMaxSize locks a layout's OWN widget to exactly its
// sizeHint(), continuously, whenever content changes - not a one-time
// adjustSize() that would go stale the moment a checkbox shows/hides a
// row. Applied to the central widget's layout (not the QMainWindow
// itself), so the top-level window still reports a free-form size to
// Windows (keeps the normal title bar/resize-cursor chrome) while always
// ending up exactly content-sized because nothing inside it can be any
// other size.
//
// Width is still freely resizable and persisted (X/Y position + width) -
// only HEIGHT is deliberately never saved/restored, since restoring a
// stale saved height would immediately fight the auto-height behavior on
// every relaunch. This is why these two helpers replace the old
// restoreGeometry()/saveGeometry() pair (an opaque full-geometry blob)
// rather than just adding auto-height on top of them - the two
// approaches store genuinely incompatible things under the hood.
namespace hl2::gui {

inline void EnableAutoHeight(QMainWindow* window, const QString& settingsKeyPrefix) {
    QWidget* central = window->centralWidget();
    if (central && central->layout()) central->layout()->setSizeConstraint(QLayout::SetMinAndMaxSize);

    QSettings settings;
    if (settings.contains(settingsKeyPrefix + "/pos")) window->move(settings.value(settingsKeyPrefix + "/pos").toPoint());
    int width = settings.value(settingsKeyPrefix + "/width", window->width()).toInt();
    // Height is deliberately NOT read back from settings here -
    // central->layout()'s own SetMinAndMaxSize constraint just above
    // already forces it to the real content height. Real bug found
    // 2026-09-12 (user: "below supply current fan there is alot of
    // wasted space" on the Amplifier window) - this used to instead call
    // window->resize(width, window->height()), which re-imposes whatever
    // height the constructor's own initial resize(w, h) call happened to
    // guess (a claim the old comment here got wrong - "Qt corrects it
    // anyway" - nothing ever did). That guess goes stale the moment real
    // content later shrinks (e.g. amplifier_window.cpp's own 2026-09-06
    // Supply/Current/Fan consolidation removed two rows worth of height
    // with nobody revisiting its resize(420, 520) literal), and since
    // QMainWindowLayout just leaves unused space blank below a central
    // widget capped smaller than the window's own explicit size, nothing
    // ever corrects it afterward either. window->sizeHint() reflects the
    // QMainWindow's real computed size around the now size-constrained
    // central widget (setSizeConstraint already invalidated any stale
    // cached sizeHint, so this recomputes fresh) - correct regardless of
    // whatever height any individual window's own constructor guessed.
    window->resize(width, window->sizeHint().height());
    KeepOnAScreen(window); // 2026-11-22: stays on the screen it was on, see window_placement.hpp, see window_placement.hpp's own remarks
}

// Scrolling variant (2026-10-09, user: "needs a larger panel ... you cant see all of the EQ graphic and apply and close"): puts `content` in a
// scroll area as the window's central widget, and keeps the window height fitted to the content (growing or shrinking as groups are shown
// or hidden) up to 90% of the screen; anything taller scrolls. Width is whatever the window has (a horizontal bar appears only if needed).
class ScrollFit : public QObject {
public:
    ScrollFit(QMainWindow* window, QWidget* content) : QObject(window), _window(window) {
        _scroll = new QScrollArea(window);
        _scroll->setWidgetResizable(true);
        _scroll->setFrameShape(QFrame::NoFrame);
        _scroll->setWidget(content);
        window->setCentralWidget(_scroll);
        _timer = new QTimer(this);
        _timer->setSingleShot(true);
        _timer->setInterval(0);
        connect(_timer, &QTimer::timeout, this, [this] { Fit(); });
        content->installEventFilter(this);
    }
    void Fit() {
        const QScreen* screen = QGuiApplication::primaryScreen();
        const int cap = screen ? static_cast<int>(screen->availableGeometry().height() * 0.9) : 900;
        const int wanted = _scroll->widget()->sizeHint().height() + 8;
        _window->resize(_window->width(), std::clamp(wanted, 300, cap));
        KeepOnAScreen(_window);
    }
protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::LayoutRequest && _window->isVisible()) _timer->start();
        return QObject::eventFilter(watched, event);
    }
private:
    QMainWindow* _window;
    QScrollArea* _scroll = nullptr;
    QTimer* _timer = nullptr;
};

inline void SaveAutoHeightGeometry(QMainWindow* window, const QString& settingsKeyPrefix) {
    QSettings settings;
    settings.setValue(settingsKeyPrefix + "/pos", window->pos());
    settings.setValue(settingsKeyPrefix + "/width", window->width());
}

} // namespace hl2::gui
