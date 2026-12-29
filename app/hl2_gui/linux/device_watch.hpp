#pragma once

#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>

class QWidget;

namespace hl2::gui {

/// The saved ids that are neither empty (the system default, which is always there) nor among the devices present.
inline QStringList MissingDevices(const QStringList& saved, const QSet<QString>& present) {
    QStringList missing;
    for (const QString& id : saved)
        if (!id.isEmpty() && !id.contains(' ') && !present.contains(id) && !missing.contains(id)) missing << id;
    return missing;
}

// Linux: the sound server moves a stream to another device without a word, so this looks every few seconds and says when a
// chosen device has gone (or was never there).
class DeviceWatch : public QObject {
public:
    explicit DeviceWatch(QWidget* window);

private:
    void Check();

    QWidget* _window;   // the parent
    QTimer _timer;
    QSet<QString> _told;
};

} // namespace hl2::gui
