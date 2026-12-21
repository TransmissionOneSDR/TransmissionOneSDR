#pragma once

#include <QRhiWidget>
#include <QTimer>
#include <memory>

namespace hl2::gui {

// A failed QRhi render (lost graphics device, API clash) used to freeze the view silently. Log it and ask for a redraw a second
// later, up to five times in a row; the budget is refilled whenever a frame is actually presented.
inline void InstallRenderFailedRetry(QRhiWidget* widget, const char* name) {
    auto failures = std::make_shared<int>(0);
    QObject::connect(widget, &QRhiWidget::frameSubmitted, widget, [failures] { *failures = 0; });
    QObject::connect(widget, &QRhiWidget::renderFailed, widget, [widget, failures, name] {
        qWarning("%s: render failed (%d in a row)", name, *failures + 1);
        if ((*failures)++ < 5) QTimer::singleShot(1000, widget, [widget] { widget->update(); });
    });
}

} // namespace hl2::gui
