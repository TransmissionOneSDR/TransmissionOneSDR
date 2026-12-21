#pragma once

#include <QUrl>
#include <QWidget>

class QLineEdit;
class QPushButton;
class QLabel;
#ifdef HL2_ENABLE_LIVE_MAP
class QWebEngineView;
#endif

// YouTube live chat mini viewer, 2026-09-17 (user: "add a youtube mini
// viewer in the app for when i am streaming live on youtube more just for
// the live chat as i use obs for everything else") - OBS handles the
// actual broadcast/video capture; this is purely a small standalone
// window showing the live chat panel so the operator can read/follow it
// without alt-tabbing to a browser. Loads YouTube's own real "popout
// chat" page (https://www.youtube.com/live_chat?is_popout=1&v=<ID> - the
// exact URL YouTube's own "Popout chat" link generates, so no
// embed_domain/iframe cross-origin concerns apply - this is a normal
// top-level navigation, not an embed). Same QWebEngineView-hosted,
// Qt::Window-flagged, lazily-constructed-on-first-click pattern as
// LiveMapWidget/MapsWindow::EnsureLiveTab (see that class's own remarks
// for why eager construction of a QWebEngineView is a real, confirmed
// RX-audio-breaking regression in this app - MainWindow only ever
// constructs this window from its own ShowYouTubeChatWindow, never at
// startup).
namespace hl2::gui {

class YouTubeChatWindow : public QWidget {
    Q_OBJECT

public:
    explicit YouTubeChatWindow(QWidget* parent = nullptr);

    /// YouTube's own popout chat page for a saved video ID, or an empty address when there is none.
    [[nodiscard]] static QUrl ChatUrl(const QString& videoId);

    /// Loads the chat of the stream whose watch URL or video ID is given (the same as pasting it and pressing Load).
    void LoadVideo(const QString& urlOrId);

private:
    void OnLoadClicked();
    /// Pulls an 11-character YouTube video ID out of a pasted watch/live/
    /// embed/youtu.be URL, or passes a bare 11-char ID straight through.
    /// Returns an empty string if nothing recognizable is found.
    static QString ExtractVideoId(const QString& input);

    QLineEdit* _urlEdit = nullptr;
    QPushButton* _loadButton = nullptr;
    QLabel* _statusLabel = nullptr;
#ifdef HL2_ENABLE_LIVE_MAP
    QWebEngineView* _view = nullptr;
#else
    /// Real fallback, not a crash - some builds of this app have
    /// HL2_ENABLE_LIVE_MAP off (see WeatherMapWidget/LiveMapWidget's own
    /// identical fallback for why: the qtwebengine vcpkg dependency isn't
    /// always built).
    QLabel* _unavailableLabel = nullptr;
#endif
};

} // namespace hl2::gui
