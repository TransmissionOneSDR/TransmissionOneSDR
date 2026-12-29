#pragma once

#include <functional>

#include <QWidget>

#include "hl2/dxcluster/spot_parser.hpp"
#include "hl2/logbook/qso_repository.hpp"

class QCloseEvent;
class QContextMenuEvent;
class QMenu;
class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
class QWebEngineView;

// Maps Phase 1 (2026-08-14) - Tab 2 ("Live"): a QWebEngineView wrapper
// hosting resources/live_map.html (Leaflet spot map + propagation heatmap)
// - see live_map.html's own header remarks for the design (no 3D globe,
// no WebView2 bridge, in-page propagation fetch instead of a native poller).
//
// This widget is deliberately dumb about map rendering itself - all of
// that lives in the bundled HTML/JS. Its own job is: load the page, push
// the home marker once on load, and forward each DxClusterPanel::
// SpotReceived signal into the page's plotSpot(...) via
// QWebEnginePage::runJavaScript. Spot coloring reuses hl2::dxcluster::
// SpotStatus::Evaluate exactly as DxClusterPanel::RowColorHex already
// does - no new coloring logic.
namespace hl2::gui {

class DxClusterPanel;

class LiveMapWidget : public QWidget {
    Q_OBJECT

public:
    /// The page has two views, each opened as its own window: the live DX spot map (Logbook > Maps > Live Map) and the propagation map
    /// (View > Propagation Map, with the band-conditions overlay).
    enum class Mode { SpotMap, Propagation };

    explicit LiveMapWidget(QWidget* parent = nullptr, Mode mode = Mode::SpotMap);

    /// The propagation map's own right-click actions (band conditions panel, refresh, reset view). Nothing is added for the spot map.
    void FillPropagationMenu(QMenu& menu);
    /// The map is part of a HUD: a right-click on it is handed over (screen position) instead of opening a menu here.
    void SetContextMenuHandler(std::function<void(const QPoint&)> handler);

    /// Remembers this window's position and size under `key` (QSettings) between runs.
    void SetGeometryKey(const QString& key);

    /// repo: MapsWindow's own non-owning pointer (LogbookWindow's own
    /// QsoRepository) - used only for SpotStatus::Evaluate's own
    /// worked-before lookups when coloring a newly received spot, same
    /// read-only usage as DxClusterPanel's own _repo.
    void SetRepo(hl2::logbook::QsoRepository* repo);

    /// Connects to `panel`'s new SpotReceived signal so every live spot
    /// this panel receives (from whichever telnet servers are connected)
    /// gets plotted here too. Safe to call once; a second call would
    /// double-connect (Phase 1 doesn't need to re-target a different
    /// panel at runtime).
    void SetDxClusterPanel(DxClusterPanel* panel);

    /// Re-sends the band-conditions overlay with the application's current accent colour (called when the operator changes the accent).
    void RefreshColours();
    /// Gives the page the application's own colours and floating-panel gradient (2026-10-13, user: the live map windows should match the
    /// rest of the system's gradient fills): the toolbars, buttons and legend are re-styled from the same theme the Qt panels use.
    void ApplyAppTheme();

    /// Chooses the spot map's base map from the program (the HUD's buttons): "osm", "satellite", "topo" or "space" (the page's own drop-down values). Applied as
    /// soon as the page has loaded when it has not yet.
    void SetBaseMap(const QString& value);
    bool PageStyled() const { return _pageStyled; }   // the page has loaded and had its look applied (a HUD keeps the window hidden until then)
    /// Takes the page's own base-map drop-down off the screen (the HUD has its own buttons for it).
    void HideBaseMapSelect() { _hideBaseMapSelect = true; ApplyBaseMapChoice(); }
    /// Takes the page's own backdrop away (page and panel backgrounds, map sea colour) and fades the map tiles, on a see-through window, so the map floats over what is
    /// behind it (the HUD's web maps). Call before the window is first shown.
    void SetTransparentLook();

protected:
    void closeEvent(QCloseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void ShowContextMenu(const QPoint& globalPos);
    std::function<void(const QPoint&)> _onContextMenu;
    void OnPageLoadFinished(bool ok);
    void OnSpotReceived(const hl2::dxcluster::Spot& spot);
    void ReplaySpots();   // clears the page's pins and plots the panel's current spots of the active log (Ham or 11m CB)
    bool SpotInActiveLog(const hl2::dxcluster::Spot& spot) const;
    void PushHomeMarker();
    void ApplyTransparentCss();   // the see-through look's style, sent to the page once it has loaded (after the app theme)
    void ApplyBaseMapChoice();   // sends the base map and the drop-down hiding to the page once it has loaded
    /// Fetches the propagation list (prop.kc2g.com) from the program and hands it to the page: the page cannot read it itself
    /// (the server sends no CORS header), and it needs tidying first (see propagation_feed.hpp).
    void FetchPropagation();
    void OnPropagationReply(QNetworkReply* reply);
    void ShowPropagationStatus(const QString& text);
    /// Sends the band-conditions overlay (advice, day/night table, solar figures) to the page, in the application's accent colour.
    void PushBandConditions();

    hl2::logbook::QsoRepository* _repo = nullptr; // not owned
    QWebEngineView* _view = nullptr;
    bool _pageLoaded = false;
    bool _pageStyled = false;
    DxClusterPanel* _panel = nullptr;   // not owned
    bool _elevenM = false;              // the log the pins follow: 11m CB (true) or Ham
    QString _baseMap;                 // the base map asked for (empty = the page's own choice)
    bool _hideBaseMapSelect = false;
    bool _transparentLook = false;
    Mode _mode = Mode::SpotMap;
    QString _geometryKey;
    QNetworkAccessManager* _network = nullptr;
    QTimer* _propagationTimer = nullptr;
};

} // namespace hl2::gui
