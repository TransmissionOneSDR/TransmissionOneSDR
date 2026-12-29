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

// Scrolling variant: puts `content` in a scroll area as the window's central widget. The window opens short (the rest scrolls) and keeps
// whatever height the operator drags it to, saved under `<key>/height` (2026-12-22, user: the long windows did not fit the screen; they
// used to stretch to their contents, up to 90% of the screen, which also undid any resizing). It never stays taller than the screen.
class ScrollFit : public QObject {
public:
    ScrollFit(QMainWindow* window, QWidget* content, const QString& key) : QObject(window), _window(window), _key(key + "/height") {
        auto* scroll = new QScrollArea(window);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(content);
        window->setCentralWidget(scroll);
        window->resize(window->width(), std::max(300, QSettings().value(_key, 700).toInt()));
        window->installEventFilter(this);
    }
protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Show) KeepHeightOnScreen();
        else if (event->type() == QEvent::Resize && _window->isVisible() && !_window->isMaximized()) QSettings().setValue(_key, _window->height());
        return QObject::eventFilter(watched, event);
    }
private:
    void KeepHeightOnScreen() {
        const QScreen* screen = _window->screen() ? _window->screen() : QGuiApplication::primaryScreen();
        if (!screen) return;
        const QRect usable = screen->availableGeometry();
        const int frameExtra = std::max(0, _window->frameGeometry().height() - _window->height());
        const int cap = std::max(300, std::min(static_cast<int>(usable.height() * 0.9), usable.height() - frameExtra));
        if (_window->height() > cap) _window->resize(_window->width(), cap);
        KeepOnAScreen(_window);
        const int overhang = _window->pos().y() + _window->height() + frameExtra - (usable.y() + usable.height());
        if (overhang > 0) _window->move(_window->pos().x(), std::max(usable.y(), _window->pos().y() - overhang));
    }
    QMainWindow* _window;
    QString _key;
};

inline void SaveAutoHeightGeometry(QMainWindow* window, const QString& settingsKeyPrefix) {
    QSettings settings;
    settings.setValue(settingsKeyPrefix + "/pos", window->pos());
    settings.setValue(settingsKeyPrefix + "/width", window->width());
}

} // namespace hl2::gui
