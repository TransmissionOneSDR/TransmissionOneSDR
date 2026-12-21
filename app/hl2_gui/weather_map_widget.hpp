#pragma once

#include <QNetworkAccessManager>
#include <QString>
#include <QWidget>

class QLineEdit;
class QPushButton;
class QLabel;
class QComboBox;
class QVBoxLayout;
#ifdef HL2_ENABLE_LIVE_MAP
class QWebEngineView;
#endif

namespace hl2::gui {

/// Weather radar "Waterfall Overlay" mode, 2026-09-10 - real history in
/// this class's own git log (three earlier designs tried and superseded
/// in one session: a digital-zoom crop of one fetched image, then a real
/// dynamic-zoom tile-fetching Mercator renderer with postcode/ZIP input
/// and worked-QSO/DX-spot plotting). The native version had real limits
/// (RainViewer's radar tiles don't support the zoom level a "local" view
/// needs - a live screenshot showed literal "Zoom Level Not Supported"
/// placeholder tiles), so this embeds Windy's own free map
/// (https://embed.windy.com/embed2.html) via
/// QWebEngineView, same as LiveMapWidget already does for the Maps tab's
/// own "Live" page - Windy's own servers handle projection/zoom/pan/
/// radar/wind/forecast, this widget's only real job is picking WHICH
/// location to hand it.
///
/// This is why QtWebEngine got built into this app this session (2026-
/// 09-17 build, see a project note's own memory
/// for the multi-hour history) - HL2_ENABLE_LIVE_MAP was already ON by
/// default and the Live tab's own LiveMapWidget was already real,
/// committed code; the qtwebengine vcpkg build itself was just never
/// actually finished before this. Falls back to a plain "unavailable"
/// label if some OTHER build of this app has HL2_ENABLE_LIVE_MAP off.
///
/// DX spots do NOT appear on this map (2026-09-10 scope note) - Windy's
/// embed is a cross-origin iframe-equivalent with no JS bridge this app
/// can reach into (unlike live_map.html, which IS this app's own bundled
/// page - see LiveMapWidget's own remarks for how THAT one takes live
/// spot pushes). The weather map and the spot maps are separate,
/// independent features.
///
/// Location input, 2026-09-10 (user: "local weather using an input for
/// postcode is better", "postcode and zipcode... uk and usa", "or drop
/// down list to select a country or capital city") - own independent
/// location (QSettings `weatherMap/lat`/`lon`/`postcode`), separate from
/// this app's ham "home QTH" (`stats/homeLat`/`homeLon`, used for DXCC
/// distance/bearing elsewhere and left untouched here). Falls back to
/// the ham home location (Settings > Display > Location and Chat > Home location), then a neutral
/// world default, if no weather-specific location has ever been set.
/// Postcode/ZIP lookups use free, keyless services: api.postcodes.io for
/// the UK plus Zippopotam.us for US ZIP.
class WeatherMapWidget : public QWidget {
    Q_OBJECT

public:
    explicit WeatherMapWidget(QWidget* parent = nullptr);

    /// Real construction of the embedded map, deferred until the user
    /// actually selects Weather Radar as their overlay mode (2026-09-10
    /// continued - live-found regression: this widget used to build its
    /// QWebEngineView and load Windy's page unconditionally in the
    /// constructor, meaning EVERY app launch spun up Chromium's GPU
    /// process on both RX1 and RX2 regardless of which overlay mode the
    /// user actually had selected - the exact same eager-construction
    /// mechanism already found and fixed for the Live tab's LiveMapWidget
    /// this same session (see MapsWindow::EnsureLiveTab's own remarks),
    /// just never applied here too. Confirmed live by the user: GPU-
    /// Accelerated Spectrum (OpenGLSpectrumRenderer, WGL-based) rendered
    /// solid black merely from starting the app, while GPU-Accelerated
    /// Spectrum (QRhi, Direct3D11-based) was unaffected - consistent with
    /// Chromium's GPU process only conflicting with the WGL/OpenGL
    /// surface, not the D3D11 one. Idempotent - safe to call repeatedly.
    void Activate();

    /// Re-reads the ham home QTH fallback from QSettings (only actually
    /// used as the map location if no weather-specific postcode/city has
    /// been set) and reloads. Safe to call any time - a no-op until
    /// Activate() has been called at least once (see its own remarks).
    void Refresh();

private:
    void OnPostcodeLookup();
    /// Quick-select alternative to typing a postcode/ZIP - a small
    /// built-in table of major countries' capitals (kNamedLocations,
    /// weather_map_widget.cpp's own anonymous namespace), no network
    /// lookup needed since the coordinates are already known.
    void OnLocationComboSelected(int index);
    /// Points the embedded Windy map at (lat,lon) and persists it as the
    /// weather-specific location (see this class's own header remarks).
    void LoadForLocation(double lat, double lon);
#ifdef HL2_ENABLE_LIVE_MAP
    /// Builds _view and inserts it into the layout - only ever called
    /// from Activate(), never from the constructor. See Activate()'s own
    /// remarks for why.
    void EnsureView();
#endif

    QNetworkAccessManager _manager; // postcode/ZIP geocoding only - Windy itself needs lat/lon, not an address string

    QVBoxLayout* _rootLayout = nullptr; // stashed so EnsureView() can insert _view long after the constructor returns
    bool _activated = false;

    QLineEdit* _postcodeEdit = nullptr;
    QPushButton* _postcodeGoButton = nullptr;
    QLabel* _postcodeStatusLabel = nullptr;
    QComboBox* _locationCombo = nullptr;
#ifdef HL2_ENABLE_LIVE_MAP
    QWebEngineView* _view = nullptr;
#else
    QLabel* _unavailableLabel = nullptr;
#endif

    double _centerLat = 0.0;
    double _centerLon = 0.0;

    bool _hasHome = false; // ham home QTH, fallback only - see this class's own header remarks
    double _homeLat = 0.0;
    double _homeLon = 0.0;
};

} // namespace hl2::gui
