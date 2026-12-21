#pragma once

#include <QObject>
#include <QString>

namespace hl2::gui {

/// Where the live captions arrive (2026-12-09): MainWindow passes every caption from the translation service here, and every caption board on screen
/// (the Live Captions window and the Live Captions HUDs) listens. GUI thread only.
class CaptionFeed : public QObject {
    Q_OBJECT
public:
    static CaptionFeed& Instance() {
        static CaptionFeed feed;
        return feed;
    }
    void Publish(const QString& text, const QString& original, bool uncertain) { emit Caption(text, original, uncertain); }

signals:
    void Caption(const QString& text, const QString& original, bool uncertain);

private:
    CaptionFeed() = default;
};

} // namespace hl2::gui
