#include "psk_map_window.hpp"
#include "window_options_menu.hpp"

#include <QCloseEvent>
#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#ifdef HL2_ENABLE_LIVE_MAP
#include <QWebEnginePage>
#include <QWebEngineView>
#endif

#include "theme.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

QUrl PskMapWindow::MapUrl(const QString& call) {
    QUrl url(QStringLiteral("https://pskreporter.info/pskmap.html"));
    if (!call.isEmpty()) {
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("callsign"), call);
        url.setQuery(query);
    }
    return url;
}

PskMapWindow::PskMapWindow(QWidget* parent) : QWidget(parent) {
    EnableWindowOptionsMenu(this, {false, {}, {}, true});   // right-click: Settings and close (its controls are only worked in the window)
    OfferHudInOptionsMenu(this, "pskmap");
    setWindowTitle("Transmission One SDR - PSK Reporter Map");
    MarkAsPanel(this);
    setStyleSheet(PanelStyleSheet());
    resize(1000, 700);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    auto* row = new QWidget(this);
    auto* rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->addWidget(new QLabel("Callsign:", row));
    _callEdit = new QLineEdit(row);
    _callEdit->setMaximumWidth(140);
    QSettings settings;
    _callEdit->setText(settings.value("heard/callsign", settings.value("dxcluster/hamCallsign").toString()).toString().toUpper());
    rowLayout->addWidget(_callEdit);
    _showButton = new QPushButton("Show", row);
    connect(_showButton, &QPushButton::clicked, this, [this] { Load(); });
    connect(_callEdit, &QLineEdit::returnPressed, this, [this] { Load(); });
    rowLayout->addWidget(_showButton);
    _browserButton = new QPushButton("Open in browser", row);
    connect(_browserButton, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(MapUrl(_callEdit->text().trimmed().toUpper())); });
    rowLayout->addWidget(_browserButton);
    rowLayout->addStretch(1);
    root->addWidget(row);

    _status = new QLabel("The map is PSK Reporter's own page (pskreporter.info). It needs an internet connection; use its own boxes to choose band, mode and time.", this);
    _status->setWordWrap(true);
    root->addWidget(_status);

#ifdef HL2_ENABLE_LIVE_MAP
    _view = new QWebEngineView(this);
    root->addWidget(_view, 1);
    connect(_view, &QWebEngineView::loadFinished, this, [this](bool ok) {
        if (ok) RefreshColours();
    });
#else
    _unavailable = new QLabel("This build has no web view; use Open in browser.", this);
    root->addWidget(_unavailable, 1);
#endif
    if (settings.contains("pskMapWindow/geometry")) restoreGeometry(settings.value("pskMapWindow/geometry").toByteArray());
    KeepOnAScreen(this);
}

// The page is PSK Reporter's, so only its colours are changed (a style sheet added on top of theirs): the application's dark panel colours and accent for the
// page, its boxes, buttons, links and dialogs, and the map's own sea colour. The page's own layout and what it shows are untouched.
void PskMapWindow::RefreshColours() {
#ifdef HL2_ENABLE_LIVE_MAP
    _view->page()->runJavaScript(ColourScript());
#endif
}

QString PskMapWindow::ColourScript() {
    const QString accent = AccentColor(PanelAccentPresetName()).name();
    const QString accentLight = AccentLightColor().name();
    const QString css = QString(
        "html, body { background: #0b0c0f !important; color: #e8e8ea !important; }"
        "a { color: %1 !important; } a:visited { color: %2 !important; }"
        "select, input, textarea, button, .ui-button { background: #1a1c21 !important; color: #e8e8ea !important; border: 1px solid #26282d !important; border-radius: 6px !important; }"
        "select:hover, input:hover, button:hover { background: #21232a !important; border-color: %1 !important; }"
        "button, input[type=button], input[type=submit], .ui-button { border-color: %1 !important; color: %2 !important; }"
        "#container1, #bottom { background: #0e0f13 !important; color: #e8e8ea !important; }"
        ".ui-dialog, .ui-widget-content { background: #0e0f13 !important; color: #e8e8ea !important; border-color: #26282d !important; }"
        ".ui-dialog .ui-dialog-titlebar, .ui-widget-header { background: #1a1c21 !important; color: #e8e8ea !important; border-color: #26282d !important; }"
        "#mapconreportmap { background: #0a1220 !important; }"
        ".ol-zoom button, .ol-control button { background: #1a1c21 !important; color: #e8e8ea !important; border: 1px solid #26282d !important; }"
        ".ol-attribution, .ol-attribution ul, .ol-attribution button { background: rgba(14,15,19,0.75) !important; color: #9a9a9e !important; }"
        ".ol-viewport .ol-layers > .ol-layer:first-child { filter: brightness(0.7) saturate(0.8); }"   // the bright base map is dimmed to sit with the dark panels
        ".ol-attribution a { color: %1 !important; }").arg(accent, accentLight);
    const QString literal = QString::fromUtf8(QJsonDocument(QJsonArray{css}).toJson(QJsonDocument::Compact));   // ["..."]: quotes and backslashes need no escaping of their own
    return QString("(function(){var s=document.getElementById('hl2Theme');"
                   "if(!s){s=document.createElement('style');s.id='hl2Theme';document.head.appendChild(s);}"
                   "s.textContent=%1[0];})();").arg(literal);
}

void PskMapWindow::Load() {
    const QString call = _callEdit->text().trimmed().toUpper();
    QSettings().setValue("heard/callsign", call);
#ifdef HL2_ENABLE_LIVE_MAP
    _view->setUrl(MapUrl(call));
#endif
    _loaded = true;
}

void PskMapWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    const QString call = QSettings().value("heard/callsign", _callEdit->text()).toString().toUpper();   // Where I'm Heard may have changed it
    const bool changed = !event->spontaneous() && call != _callEdit->text().trimmed().toUpper();   // not on a restore from minimised
    if (changed) _callEdit->setText(call);
    if (!_loaded || changed) Load();   // loaded the first time it is shown, never at start-up
}

void PskMapWindow::closeEvent(QCloseEvent* event) {
    QSettings().setValue("pskMapWindow/geometry", saveGeometry());
    event->ignore();
    hide();
}

} // namespace hl2::gui
