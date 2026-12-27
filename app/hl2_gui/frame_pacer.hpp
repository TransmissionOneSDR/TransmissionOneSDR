#pragma once

// Linux only. Once a window holds a GPU view (QRhiWidget / QOpenGLWidget),
// Qt 6 copies the WHOLE window image on every redraw in which anything
// raster changed, even one small meter (QBackingStoreDefaultCompositor::
// toTexture detaches the image before uploading the dirty part). At 4K that
// is about 33 MB per redraw, so the number of redraws is what matters.
//
// This holds such a window's redraws to one per interval: changes that
// arrive in between are drawn together. Raster-only windows are left alone.
//
//   HL2_FRAME_MS=33   interval in ms (default 33, 0 switches pacing off)
//   HL2_FRAME_STATS=1 print redraws per second and their cost every 5 s

#include <QElapsedTimer>
#include <QCoreApplication>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QWidget>
#include <QWindow>

#include <cstdio>

class FramePacer : public QObject {
public:
    explicit FramePacer(QObject* parent) : QObject(parent) {
        bool ok = false;
        const int ms = qEnvironmentVariableIntValue("HL2_FRAME_MS", &ok);
        _intervalMs = ok ? qBound(0, ms, 200) : 33;
        _stats = qEnvironmentVariableIntValue("HL2_FRAME_STATS") != 0;
        _clock.start();
    }

    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() != QEvent::UpdateRequest || !object->isWidgetType()) return false;
        auto* window = static_cast<QWidget*>(object);
        if (!window->isWindow() || !window->windowHandle() ||
            window->windowHandle()->surfaceType() == QSurface::RasterSurface) {
            return false;
        }

        if (!_windows.contains(window)) {
            connect(window, &QObject::destroyed, this, [this](QObject* gone) { _windows.remove(gone); });
        }
        State& state = _windows[window];
        const qint64 now = _clock.elapsed();
        const qint64 wait = state.lastMs + _intervalMs - now;
        // 2 ms of slack, so a timer that fires a touch early is not re-armed.
        if (wait > 2) {
            if (!state.pending) {
                state.pending = true;
                QTimer::singleShot(static_cast<int>(wait), Qt::PreciseTimer, window, [this, window] {
                    _windows[window].pending = false;
                    QCoreApplication::postEvent(window, new QEvent(QEvent::UpdateRequest), Qt::LowEventPriority);
                });
            }
            return true;
        }
        state.lastMs = now;
        if (!_stats) return false;

        // Deliver it here so it can be timed.
        QElapsedTimer cost;
        cost.start();
        object->event(event);
        report(cost.nsecsElapsed());
        return true;
    }

private:
    struct State {
        qint64 lastMs = -1000;
        bool pending = false;
    };

    void report(qint64 costNs) {
        ++_frames;
        _busyNs += costNs;
        const qint64 now = _clock.elapsed();
        const qint64 span = now - _reportMs;
        if (span < 5000) return;
        std::fprintf(stderr, "frames: %.1f/s, %.1f ms each, %.0f%% of a core\n",
                     _frames * 1000.0 / span, _busyNs / 1e6 / _frames, _busyNs / 1e4 / span);
        _reportMs = now;
        _frames = 0;
        _busyNs = 0;
    }

    QHash<QObject*, State> _windows;
    QElapsedTimer _clock;
    qint64 _reportMs = 0;
    qint64 _busyNs = 0;
    int _frames = 0;
    int _intervalMs = 33;
    bool _stats = false;
};
