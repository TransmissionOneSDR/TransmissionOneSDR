#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QWidget>

namespace hl2::gui {

/// Keeps HUDs and other windows from covering a menu, or a window of this program while it is being used (Settings, anything from View).
/// Whatever their display settings, the ones lying over it are made invisible, which also lets clicks through, and come back afterwards.
/// Nothing else about them is changed. The main window is left alone: HUDs are meant to lie over that.
class FrontGuard : public QObject {
public:
    explicit FrontGuard(QWidget* mainWindow);

    /// Hides what lies over any of `inUse` and gives back everything else. Called by the timer with what is in use now.
    void Sweep(const QList<QWidget*>& inUse);

private:
    [[nodiscard]] QList<QWidget*> InUse() const;

    struct Hidden {
        QPointer<QWidget> window;
        qreal opacity = 1.0;
    };
    QPointer<QWidget> _mainWindow;
    QHash<QWidget*, Hidden> _hidden;
};

} // namespace hl2::gui
