#include "live_map_widget.hpp"

#include <algorithm>
#include <vector>

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QContextMenuEvent>
#include <QDir>
#include <QMenu>
#include <QCloseEvent>
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QSettings>
#include <QUrl>
#include <QVBoxLayout>
#include <QWebEnginePage>
#include <QWebEngineSettings>
#include <QWebEngineView>

#include "dx_cluster_panel.hpp"
#include "hl2/dxcluster/spot_status.hpp"
#include "propagation_feed.hpp"
#include "band_conditions.hpp"
#include "band_conditions_service.hpp"
#include "theme.hpp"
#include "window_options_menu.hpp"
#include "spot_json.hpp"

using namespace hl2::dxcluster;
using namespace hl2::logbook;

namespace hl2::gui {

LiveMapWidget::LiveMapWidget(QWidget* parent, Mode mode) : QWidget(parent), _mode(mode) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    _view = new QWebEngineView(this);
    layout->addWidget(_view);

    // 2026-09-11 real bug found live (user: "live maps in the logbook not
    // working") - QWebEngineSettings::LocalContentCanAccessRemoteUrls
    // defaults to false, which silently blocks a file:// page (this one)
    // from loading ANY remote http(s) resource - not just fetch()/XHR,
    // but plain <script src>/<link>/<img> tags too. Confirmed live via
    // QtWebEngine's remote-debugging-port: Leaflet's own <script src=
    // cdnjs...> in live_map.html never executed (`typeof L === "undefined"`
    // after load), and a page-side fetch() to the same host failed with
    // "Failed to fetch" - both symptoms of this exact Qt-specific
    // restriction, not a network/CORS/CDN problem (the same URLs are
    // reachable fine from outside the page). WeatherMapWidget never hit
    // this because it navigates straight to a real https:// URL
    // (embed.windy.com), never file://.
    _view->settings()->setAttribute(QWebEngineSettings::LocalContentCanAccessRemoteUrls, true);

    connect(_view, &QWebEngineView::loadFinished, this, &LiveMapWidget::OnPageLoadFinished);
    if (mode == Mode::Propagation) {   // its own menu instead of the web browser's Back / Reload one (the spot map keeps that until it is part of a HUD)
        _view->setContextMenuPolicy(Qt::CustomContextMenu);
    }
    connect(_view, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) { ShowContextMenu(_view->mapToGlobal(at)); });

    // The propagation heat map's data is fetched here, every 15 minutes while the map is showing (see FetchPropagation).
    _network = new QNetworkAccessManager(this);
    connect(_network, &QNetworkAccessManager::finished, this, &LiveMapWidget::OnPropagationReply);
    _propagationTimer = new QTimer(this);
    _propagationTimer->setInterval(15 * 60 * 1000);
    connect(_propagationTimer, &QTimer::timeout, this, [this] {
        if (!isVisible() || _mode != Mode::Propagation) return;
        FetchPropagation();
        BandConditionsService::Instance().FetchIfNeeded(false);   // the service itself only goes out at most once an hour
    });
    connect(&BandConditionsService::Instance(), &BandConditionsService::Updated, this, [this] { if (_mode == Mode::Propagation) PushBandConditions(); });

    // Same "ship a runtime asset next to the exe" mechanism this app
    // already uses for its DLLs (WDSP_RUNTIME_DLLS/sqlite3/Qt6 - see
    // CMakeLists.txt's own POST_BUILD copy steps) rather than a Qt
    // resource (.qrc) system - no .qrc precedent exists in this project
    // yet, see this feature's own plan for why the DLL-copy convention
    // was preferred.
    QString htmlPath = QDir(QCoreApplication::applicationDirPath()).filePath("resources/live_map.html");
    QUrl url = QUrl::fromLocalFile(htmlPath);
    url.setQuery(mode == Mode::Propagation ? "view=prop" : "view=spot");   // which of the page's two views this window shows
    _view->setUrl(url);
}

void LiveMapWidget::SetRepo(QsoRepository* repo) { _repo = repo; }

void LiveMapWidget::FillPropagationMenu(QMenu& menu) {
    if (_mode != Mode::Propagation) return;
    QAction* panel = menu.addAction("Show or hide the band conditions panel");
    panel->setEnabled(_pageLoaded);
    connect(panel, &QAction::triggered, this, [this] { _view->page()->runJavaScript("toggleBandPanel()"); });
    QAction* refresh = menu.addAction("Refresh propagation data now");
    refresh->setEnabled(_pageLoaded);
    connect(refresh, &QAction::triggered, this, [this] {
        FetchPropagation();
        BandConditionsService::Instance().FetchIfNeeded(false);   // the solar figures: still at most once an hour
        PushBandConditions();
    });
    QAction* reset = menu.addAction("Reset the map view");
    reset->setEnabled(_pageLoaded);
    connect(reset, &QAction::triggered, this, [this] { _view->page()->runJavaScript("if (propMap) propMap.setView([20, 0], 1)"); });
}

void LiveMapWidget::SetContextMenuHandler(std::function<void(const QPoint&)> handler) {
    _onContextMenu = std::move(handler);
    if (_onContextMenu) _view->setContextMenuPolicy(Qt::CustomContextMenu);
}

// The web view asks through its own signal (ShowContextMenu); an event that climbs up to here is the same click and is swallowed.
void LiveMapWidget::contextMenuEvent(QContextMenuEvent* event) { event->accept(); }

void LiveMapWidget::ShowContextMenu(const QPoint& globalPos) {
    if (_onContextMenu) {
        _onContextMenu(globalPos);
        return;
    }
    if (_mode != Mode::Propagation) return;
    auto* menu = new QMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setStyleSheet(PanelStyleSheet());
    FillPropagationMenu(*menu);
    FillWindowOptionsMenu(*menu, this, {false, {}, {}, true});   // the change to a HUD, and Close
    menu->popup(globalPos);
}

void LiveMapWidget::SetDxClusterPanel(DxClusterPanel* panel) {
    if (!panel) return;
    _panel = panel;
    _elevenM = panel->ActiveLog() == "11m";
    connect(panel, &DxClusterPanel::SpotReceived, this, &LiveMapWidget::OnSpotReceived);
    connect(panel, &DxClusterPanel::ActiveLogChanged, this, [this](const QString& logKey) {
        _elevenM = logKey == "11m";
        ReplaySpots();
    });
}

bool LiveMapWidget::SpotInActiveLog(const Spot& spot) const {
    return (QString::fromStdString(spot.band).toUpper() == "11M") == _elevenM;
}

void LiveMapWidget::ReplaySpots() {
    if (!_pageLoaded) return;
    _view->page()->runJavaScript("clearSpots()");
    if (!_panel) return;
    for (const auto& spot : _panel->CurrentSpots()) OnSpotReceived(spot);
}

void LiveMapWidget::OnPageLoadFinished(bool ok) {
    if (!ok) return;
    _pageLoaded = true;
    ApplyAppTheme();
    PushHomeMarker();
    ApplyTransparentCss();
    ApplyBaseMapChoice();
    ReplaySpots();   // spots that arrived before the page loaded
    QTimer::singleShot(150, this, [this] { _pageStyled = true; });   // the look scripts have run by then
    if (_mode == Mode::Propagation) {   // the spot-map window has no use for either feed
        FetchPropagation();
        _propagationTimer->start();
        PushBandConditions();                                   // the saved figures straight away
        BandConditionsService::Instance().FetchIfNeeded(false);  // then fresh ones if they are more than an hour old
    }
}

void LiveMapWidget::SetTransparentLook() {
    _transparentLook = true;
    setAttribute(Qt::WA_TranslucentBackground);
    _view->setAttribute(Qt::WA_TranslucentBackground);
    _view->page()->setBackgroundColor(Qt::transparent);
    ApplyTransparentCss();
}

void LiveMapWidget::ApplyTransparentCss() {
    if (!_pageLoaded || !_transparentLook) return;
    // !important throughout: the app theme (ApplyAppTheme) and the page's own style set these too. Buttons and labels keep a thin outline and a dark text outline
    // so they stay readable over the spectrum; the map tiles are faded, not removed, because they are the map.
    const QString css =
        "html, body, #spotMap, #propMap, .leaflet-container { background: transparent !important; }"
        "#viewSwitcher, #mapToolbar { background: transparent !important; border: none !important; }"
        "#mapToolbar { justify-content: center !important; }"   // not display: the page hides this bar itself in the propagation view
        ".mapBtn, .viewBtn { background: transparent !important; border: 1px solid rgba(255,255,255,0.45) !important; color: #e8f4ff !important;"
        " -webkit-text-stroke: 3px rgba(0,0,0,0.8); paint-order: stroke fill; }"
        ".mapBtn.on, .viewBtn.active { border-color: #ff8a3d !important; color: #ffb27a !important; }"
        ".leaflet-tile-pane { opacity: 0.4 !important; filter: none !important; }"
        "#mapColorLegend { background: transparent !important; border: none !important; color: #e8f4ff !important;"
        " -webkit-text-stroke: 3px rgba(0,0,0,0.8); paint-order: stroke fill; }"
        "#propStatus { -webkit-text-stroke: 3px rgba(0,0,0,0.8); paint-order: stroke fill; }";
    const QString literal = QString::fromUtf8(QJsonDocument(QJsonArray{css}).toJson(QJsonDocument::Compact));   // ["..."]
    _view->page()->runJavaScript(QString("(function(){var s=document.getElementById('hudTheme');"
                                         "if(!s){s=document.createElement('style');s.id='hudTheme';document.head.appendChild(s);}"
                                         "s.textContent=%1[0];})();").arg(literal));
}

void LiveMapWidget::SetBaseMap(const QString& value) {
    _baseMap = value;
    ApplyBaseMapChoice();
}

void LiveMapWidget::ApplyBaseMapChoice() {
    if (!_pageLoaded) return;
    QString script = "(function(){var s=document.getElementById('mapStyleSelect'); if(!s) return;";
    // The page's own drop-down handles 'change' (it swaps the tile layer), so the choice goes through it.
    if (!_baseMap.isEmpty() && (_baseMap == "osm" || _baseMap == "satellite" || _baseMap == "topo" || _baseMap == "space")) {
        script += QString("s.value='%1'; s.dispatchEvent(new Event('change'));").arg(_baseMap);
    }
    if (_hideBaseMapSelect) script += "s.style.display='none';";
    script += "})();";
    _view->page()->runJavaScript(script);
}

void LiveMapWidget::PushBandConditions() {
    if (!_pageLoaded) return;
    const SolarData solar = BandConditionsService::Instance().Data();
    _view->page()->runJavaScript(BandConditionsToScript(solar, IsNightAtHome(), AccentColor().name(), AccentLightColor().name()));
}

void LiveMapWidget::RefreshColours() {
    ApplyAppTheme();
    ApplyTransparentCss();
    if (_mode == Mode::Propagation) PushBandConditions();
}

namespace {
// The floating-panel gradient as web CSS, mixed into the base colour like PanelGradientCss does for the Qt style sheets;
// the plain colour when the option is off.
QString WebPanelFill(int baseR, int baseG, int baseB) {
    const QColor base(baseR, baseG, baseB);
    if (PanelGradientCss().isEmpty()) return base.name();
    std::vector<GradientStop> stops = PanelGradientStops();
    if (stops.size() < 2) return base.name();
    std::sort(stops.begin(), stops.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
    const bool forced = qEnvironmentVariableIsSet("HL2_GRAB_PANELGRADIENT");
    const double amount = std::clamp(forced ? 60 : qApp->property("PanelGradientOpacity").toInt(), 5, 100) / 100.0;
    QString css = "linear-gradient(to bottom";
    for (const GradientStop& s : stops) {
        const QColor mixed(static_cast<int>(baseR * (1.0 - amount) + s.r * amount), static_cast<int>(baseG * (1.0 - amount) + s.g * amount),
                           static_cast<int>(baseB * (1.0 - amount) + s.b * amount));
        css += QString(", %1 %2%").arg(mixed.name()).arg(std::clamp(s.offset, 0.0, 1.0) * 100.0, 0, 'f', 1);
    }
    return css + ")";
}
}  // namespace

void LiveMapWidget::ApplyAppTheme() {
    if (!_pageLoaded) return;
    const QString accent = AccentColor(PanelAccentPresetName()).name();
    const QString css =
        QString("html, body { background: %1; color: #e8e8ea; }"
                "#viewSwitcher, #mapToolbar { background: %2; border-bottom: 1px solid #1e2025; }"
                ".viewBtn, .mapBtn, #mapStyleSelect { background: %3; border: 1px solid #26282d; color: #e8e8ea; border-radius: 8px; }"
                ".viewBtn:hover, .mapBtn:hover { background: %4; }"
                ".viewBtn.active, .mapBtn.on { background: %5; border-color: %5; color: #1a0f08; }"
                "#mapColorLegend { background: %6; border: 1px solid #26282d; border-radius: 8px; }"
                "#propStatus { color: #9a9a9e; }")
            .arg(WebPanelFill(0x0b, 0x0c, 0x0f), WebPanelFill(0x0e, 0x0f, 0x13), WebPanelFill(0x1a, 0x1c, 0x21),
                 WebPanelFill(0x21, 0x23, 0x28), accent, WebPanelFill(0x15, 0x17, 0x1b));
    // The style text goes in as a JSON string so quotes and backslashes need no escaping of their own.
    const QString literal = QString::fromUtf8(QJsonDocument(QJsonArray{css}).toJson(QJsonDocument::Compact));   // ["..."]
    _view->page()->runJavaScript(QString("(function(){var s=document.getElementById('appTheme');"
                                         "if(!s){s=document.createElement('style');s.id='appTheme';document.head.appendChild(s);}"
                                         "s.textContent=%1[0];})();").arg(literal));
}

void LiveMapWidget::SetGeometryKey(const QString& key) {
    _geometryKey = key;
    QSettings settings;
    if (settings.contains(key + "/geometry")) restoreGeometry(settings.value(key + "/geometry").toByteArray());
}

void LiveMapWidget::closeEvent(QCloseEvent* event) {
    if (!_geometryKey.isEmpty()) QSettings().setValue(_geometryKey + "/geometry", saveGeometry());
    QWidget::closeEvent(event);
}

void LiveMapWidget::FetchPropagation() {
    QNetworkRequest request{QUrl(QStringLiteral("https://prop.kc2g.com/api/stations.json"))};
    request.setHeader(QNetworkRequest::UserAgentHeader, "TransmissionOneSDR/0.1 (propagation map)");
    request.setTransferTimeout(30000);
    ShowPropagationStatus("Fetching propagation data...");
    _network->get(request);
}

void LiveMapWidget::ShowPropagationStatus(const QString& text) {
    if (!_pageLoaded) return;
    QString escaped = text;
    escaped.replace('\\', "\\\\").replace('\'', "\\'");
    _view->page()->runJavaScript(QString("var e=document.getElementById('propStatus'); if(e) e.textContent='%1';").arg(escaped));
}

void LiveMapWidget::OnPropagationReply(QNetworkReply* reply) {
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        ShowPropagationStatus("Could not fetch propagation data (no internet connection?)");
        return;
    }
    const auto stations = ParsePropagationJson(reply->readAll(), QDateTime::currentDateTimeUtc());
    if (stations.isEmpty()) {
        ShowPropagationStatus("No recent propagation measurements available");
        return;
    }
    if (_pageLoaded) _view->page()->runJavaScript(PropagationToScript(stations, QDateTime::currentMSecsSinceEpoch()));
}

void LiveMapWidget::PushHomeMarker() {
    QSettings settings;
    if (!settings.contains("stats/homeLat") || !settings.contains("stats/homeLon")) return;
    double lat = settings.value("stats/homeLat").toDouble();
    double lon = settings.value("stats/homeLon").toDouble();
    _view->page()->runJavaScript(QString("setHome(%1,%2)").arg(lat, 0, 'f', 6).arg(lon, 0, 'f', 6));
}

void LiveMapWidget::OnSpotReceived(const Spot& spot) {
    if (!_pageLoaded) return;
    if (!SpotInActiveLog(spot)) return;   // the other family (Ham vs 11m CB) is not shown

    // Same SpotStatus::Evaluate(...).ColorHex() call DxClusterPanel::
    // RowColorHex already makes for the spot table's own row coloring -
    // no new coloring logic, just reused here for map pins too.
    // The HUD's map is only given the DX cluster panel (never the logbook repository), so it takes the colour from the panel, which judges a spot exactly as its own
    // table does (11m CB spots against the 11m log, by the CB prefix number); without it every pin on a HUD came out as "unknown".
    std::string colorHex = _panel ? _panel->SpotColorHexFor(spot) : (_repo ? SpotStatus::Evaluate(*_repo, spot.dx, spot.band).ColorHex() : "#c026d3");
    QString json = SpotToJson(spot, colorHex);
    _view->page()->runJavaScript(QString("plotSpot(%1)").arg(json));
}

} // namespace hl2::gui
