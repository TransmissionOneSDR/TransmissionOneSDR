#include "youtube_chat_window.hpp"
#include "window_options_menu.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QVBoxLayout>
#include <QUrl>
#ifdef HL2_ENABLE_LIVE_MAP
#include <QWebEngineView>
#endif

#include "theme.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

YouTubeChatWindow::YouTubeChatWindow(QWidget* parent) : QWidget(parent) {
    EnableWindowOptionsMenu(this, {false, {}, {}, true});   // right-click: Settings and close (its controls are only worked in the window)
    OfferHudInOptionsMenu(this, "youtube");
    setWindowTitle("Transmission One SDR YouTube Chat");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(420, 700); // narrow/tall, matching real chat panels rather than a video-sized window
    RememberPlacement(this, "youtubeChat/geometry"); // the same place, on the same screen, next time (2026-11-22)

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(8, 8, 8, 8);
    rootLayout->setSpacing(6);

    auto* urlRow = new QWidget(this);
    auto* urlRowLayout = new QHBoxLayout(urlRow);
    urlRowLayout->setContentsMargins(0, 0, 0, 0);
    _urlEdit = new QLineEdit(urlRow);
    _urlEdit->setPlaceholderText("Stream URL or video ID");
    QString lastId = QSettings().value("youtubeChat/lastVideoId").toString();
    if (!lastId.isEmpty()) _urlEdit->setText(lastId);
    urlRowLayout->addWidget(_urlEdit, 1);
    _loadButton = new QPushButton("Load", urlRow);
    connect(_loadButton, &QPushButton::clicked, this, &YouTubeChatWindow::OnLoadClicked);
    urlRowLayout->addWidget(_loadButton);
    rootLayout->addWidget(urlRow);

    _statusLabel = new QLabel(this);
    _statusLabel->setObjectName("captionLabel");
    _statusLabel->setWordWrap(true);
    rootLayout->addWidget(_statusLabel);

#ifdef HL2_ENABLE_LIVE_MAP
    _view = new QWebEngineView(this);
    rootLayout->addWidget(_view, 1);
#else
    _unavailableLabel = new QLabel(
        "YouTube chat needs this build's QtWebEngine support, which isn't enabled.", this);
    _unavailableLabel->setWordWrap(true);
    rootLayout->addWidget(_unavailableLabel, 1);
#endif

    // Auto-load, 2026-10-03 (user: "see if it can be automatically setup
    // to run when enabled") - previously the last-used ID was only ever
    // pre-filled into the field, leaving the operator to click Load again
    // every time they reopened this window even though nothing about it
    // had changed. Loads immediately if a remembered ID exists, so
    // opening the window (once the feature's enabled in Settings > Display > Location and Chat)
    // just works without an extra manual step; a genuinely new stream
    // still needs its own URL pasted in, same as before.
    if (!lastId.isEmpty()) OnLoadClicked();
}

QUrl YouTubeChatWindow::ChatUrl(const QString& videoId) {
    const QString id = ExtractVideoId(videoId);
    return id.isEmpty() ? QUrl() : QUrl(QStringLiteral("https://www.youtube.com/live_chat?is_popout=1&v=%1").arg(id));
}

QString YouTubeChatWindow::ExtractVideoId(const QString& input) {
    const QString trimmed = input.trimmed();
    if (trimmed.isEmpty()) return {};

    // A bare 11-char YouTube ID pasted directly (letters/digits/-/_ only).
    static const QRegularExpression kBareId(QStringLiteral("^[A-Za-z0-9_-]{11}$"));
    if (kBareId.match(trimmed).hasMatch()) return trimmed;

    // watch?v=ID, youtu.be/ID, live/ID, embed/ID - the ID is always the
    // 11 id-charset characters right after one of these real YouTube URL
    // markers.
    static const QRegularExpression kUrlId(
        QStringLiteral(R"((?:v=|youtu\.be/|live/|embed/|studio\.youtube\.com/video/)([A-Za-z0-9_-]{11}))"));
    const auto match = kUrlId.match(trimmed);
    if (match.hasMatch()) return match.captured(1);

    return {};
}

void YouTubeChatWindow::LoadVideo(const QString& urlOrId) {
    _urlEdit->setText(urlOrId);
    OnLoadClicked();
}

void YouTubeChatWindow::OnLoadClicked() {
    const QString id = ExtractVideoId(_urlEdit->text());
    if (id.isEmpty()) {
        _statusLabel->setText("Couldn't find a video ID in that - paste the full stream URL or just the video ID.");
        return;
    }
    QSettings().setValue("youtubeChat/lastVideoId", id);
#ifdef HL2_ENABLE_LIVE_MAP
    _statusLabel->clear();
    // The exact URL YouTube's own "Popout chat" link generates - a normal
    // top-level page, not an iframe embed, so no embed_domain/cross-origin
    // concerns apply (see this class's own header remarks).
    _view->setUrl(ChatUrl(id));
#else
    _statusLabel->setText("QtWebEngine isn't enabled in this build.");
#endif
}

} // namespace hl2::gui
