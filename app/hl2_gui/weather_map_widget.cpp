#include "weather_map_widget.hpp"

#include "theme.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkReply>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#ifdef HL2_ENABLE_LIVE_MAP
#include <QWebEngineView>
#endif

namespace hl2::gui {
namespace {
// Neutral fallback (Greenwich, on the prime meridian) - only used if neither a
// weather-specific postcode NOR the ham home location has ever been set.
constexpr double kFallbackLat = 51.4779;
constexpr double kFallbackLon = -0.0015;

/// Quick-select country/capital table, 2026-09-10 (user: "or drop down
/// list to select a country or capital city") - a practical set of
/// major countries' capitals, not the full ISO-3166 list (~195) - easy
/// to extend later if a specific missing one comes up.
struct NamedLocation {
    const char* name;
    double lat;
    double lon;
};
constexpr NamedLocation kNamedLocations[] = {
    {"United Kingdom - London", 51.5074, -0.1278},
    {"United States - Washington DC", 38.9072, -77.0369},
    {"Ireland - Dublin", 53.3498, -6.2603},
    {"France - Paris", 48.8566, 2.3522},
    {"Germany - Berlin", 52.5200, 13.4050},
    {"Spain - Madrid", 40.4168, -3.7038},
    {"Italy - Rome", 41.9028, 12.4964},
    {"Netherlands - Amsterdam", 52.3676, 4.9041},
    {"Belgium - Brussels", 50.8503, 4.3517},
    {"Switzerland - Bern", 46.9480, 7.4474},
    {"Austria - Vienna", 48.2082, 16.3738},
    {"Portugal - Lisbon", 38.7223, -9.1393},
    {"Poland - Warsaw", 52.2297, 21.0122},
    {"Sweden - Stockholm", 59.3293, 18.0686},
    {"Norway - Oslo", 59.9139, 10.7522},
    {"Denmark - Copenhagen", 55.6761, 12.5683},
    {"Finland - Helsinki", 60.1699, 24.9384},
    {"Iceland - Reykjavik", 64.1466, -21.9426},
    {"Greece - Athens", 37.9838, 23.7275},
    {"Czechia - Prague", 50.0755, 14.4378},
    {"Hungary - Budapest", 47.4979, 19.0402},
    {"Romania - Bucharest", 44.4268, 26.1025},
    {"Ukraine - Kyiv", 50.4501, 30.5234},
    {"Russia - Moscow", 55.7558, 37.6173},
    {"Turkey - Ankara", 39.9334, 32.8597},
    {"Canada - Ottawa", 45.4215, -75.6972},
    {"Mexico - Mexico City", 19.4326, -99.1332},
    {"Brazil - Brasilia", -15.8267, -47.9218},
    {"Argentina - Buenos Aires", -34.6037, -58.3816},
    {"Chile - Santiago", -33.4489, -70.6693},
    {"Colombia - Bogota", 4.7110, -74.0721},
    {"Peru - Lima", -12.0464, -77.0428},
    {"South Africa - Pretoria", -25.7479, 28.2293},
    {"Egypt - Cairo", 30.0444, 31.2357},
    {"Nigeria - Abuja", 9.0765, 7.3986},
    {"Kenya - Nairobi", -1.2921, 36.8219},
    {"Morocco - Rabat", 34.0209, -6.8416},
    {"Israel - Jerusalem", 31.7683, 35.2137},
    {"Saudi Arabia - Riyadh", 24.7136, 46.6753},
    {"UAE - Abu Dhabi", 24.4539, 54.3773},
    {"India - New Delhi", 28.6139, 77.2090},
    {"Pakistan - Islamabad", 33.6844, 73.0479},
    {"China - Beijing", 39.9042, 116.4074},
    {"Japan - Tokyo", 35.6762, 139.6503},
    {"South Korea - Seoul", 37.5665, 126.9780},
    {"Thailand - Bangkok", 13.7563, 100.5018},
    {"Vietnam - Hanoi", 21.0278, 105.8342},
    {"Philippines - Manila", 14.5995, 120.9842},
    {"Indonesia - Jakarta", -6.2088, 106.8456},
    {"Malaysia - Kuala Lumpur", 3.1390, 101.6869},
    {"Singapore - Singapore", 1.3521, 103.8198},
    {"Australia - Canberra", -35.2809, 149.1300},
    {"New Zealand - Wellington", -41.2865, 174.7762},
};
constexpr int kNamedLocationCount = sizeof(kNamedLocations) / sizeof(kNamedLocations[0]);
} // namespace

WeatherMapWidget::WeatherMapWidget(QWidget* parent) : QWidget(parent) {
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(4, 4, 4, 4);
    rootLayout->setSpacing(4);

    // Location controls row - real child widgets in a real layout, same
    // "just works, resizes for free" convention as everything else in
    // this app that isn't a paintEvent-drawn canvas.
    auto* row = new QWidget(this);
    auto* rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    _postcodeEdit = new QLineEdit(row);
    _postcodeEdit->setPlaceholderText("UK postcode or US ZIP...");
    _postcodeEdit->setMaximumWidth(160);
    _postcodeGoButton = new QPushButton("Go", row);
    _locationCombo = new QComboBox(row);
    _locationCombo->addItem("Quick select country/city...");
    for (const auto& loc : kNamedLocations) _locationCombo->addItem(loc.name);
    _postcodeStatusLabel = new QLabel(row);
    _postcodeStatusLabel->setStyleSheet(QString("color: %1; font-weight: 600;").arg(AccentLightColorFor(this).name()));
    _postcodeStatusLabel->hide();
    connect(_postcodeGoButton, &QPushButton::clicked, this, &WeatherMapWidget::OnPostcodeLookup);
    connect(_postcodeEdit, &QLineEdit::returnPressed, this, &WeatherMapWidget::OnPostcodeLookup);
    connect(_locationCombo, &QComboBox::activated, this, &WeatherMapWidget::OnLocationComboSelected);
    rowLayout->addWidget(_postcodeEdit);
    rowLayout->addWidget(_postcodeGoButton);
    rowLayout->addWidget(_locationCombo, 1);
    rowLayout->addWidget(_postcodeStatusLabel);
    rootLayout->addWidget(row);

    // Windy's own free map embed, 2026-09-10 - see this class's own
    // header remarks for why (real projection/zoom/pan/radar/wind/
    // forecast, all Windy's own servers, none of it reimplemented here).
    //
    // NOT built here anymore (2026-09-10 continued) - see Activate()'s
    // own remarks. _rootLayout is stashed so EnsureView() can add _view
    // to it later, once actually activated.
    _rootLayout = rootLayout;
#ifndef HL2_ENABLE_LIVE_MAP
    _unavailableLabel = new QLabel("Weather map requires this app's Live Map build option (Qt WebEngine).", this);
    _unavailableLabel->setAlignment(Qt::AlignCenter);
    _unavailableLabel->setWordWrap(true);
    rootLayout->addWidget(_unavailableLabel, 1);
#endif
}

void WeatherMapWidget::Activate() {
    if (_activated) return;
    _activated = true;
#ifdef HL2_ENABLE_LIVE_MAP
    EnsureView();
#endif
    Refresh();
}

#ifdef HL2_ENABLE_LIVE_MAP
void WeatherMapWidget::EnsureView() {
    if (_view || !_rootLayout) return;
    _view = new QWebEngineView(this);
    _rootLayout->addWidget(_view, 1);
}
#endif

void WeatherMapWidget::Refresh() {
    if (!_activated) return; // real load deferred until Activate() - see this class's own header remarks
    QSettings settings;
    _hasHome = settings.contains("stats/homeLat") && settings.contains("stats/homeLon");
    _homeLat = settings.value("stats/homeLat", kFallbackLat).toDouble();
    _homeLon = settings.value("stats/homeLon", kFallbackLon).toDouble();

    // Weather-specific location takes priority over the ham home QTH -
    // see this class's own header remarks (a postcode lookup persists
    // here, not into stats/homeLat/homeLon, so it never affects DXCC
    // distance/bearing calculations elsewhere in the app).
    bool hasWeatherLocation = settings.contains("weatherMap/lat") && settings.contains("weatherMap/lon");
    double lat, lon;
    if (hasWeatherLocation) {
        lat = settings.value("weatherMap/lat").toDouble();
        lon = settings.value("weatherMap/lon").toDouble();
        _postcodeEdit->setText(settings.value("weatherMap/postcode").toString());
    } else {
        lat = _hasHome ? _homeLat : kFallbackLat;
        lon = _hasHome ? _homeLon : kFallbackLon;
    }
    LoadForLocation(lat, lon);
}

void WeatherMapWidget::LoadForLocation(double lat, double lon) {
    _centerLat = lat;
    _centerLon = lon;
#ifdef HL2_ENABLE_LIVE_MAP
    if (!_view) return;
    // QUrlQuery handles percent-encoding itself (the "/" in "km/h" and
    // the degree sign in the temp unit included) - building this by hand
    // with literal %2F/%C2%B0 escapes (as old JS string-concatenation
    // code can get away with) would collide with QString::arg's own %N
    // placeholder syntax if done via .arg() instead, a real footgun this
    // sidesteps entirely.
    QUrl url("https://embed.windy.com/embed2.html");
    QUrlQuery query;
    QString latStr = QString::number(lat, 'f', 6);
    QString lonStr = QString::number(lon, 'f', 6);
    query.addQueryItem("lat", latStr);
    query.addQueryItem("lon", lonStr);
    query.addQueryItem("detailLat", latStr);
    query.addQueryItem("detailLon", lonStr);
    query.addQueryItem("zoom", "8");
    query.addQueryItem("level", "surface");
    query.addQueryItem("overlay", "radar");
    query.addQueryItem("menu", "");
    query.addQueryItem("message", "");
    query.addQueryItem("marker", "true");
    query.addQueryItem("calendar", "now");
    query.addQueryItem("pressure", "");
    query.addQueryItem("type", "map");
    query.addQueryItem("location", "coordinates");
    query.addQueryItem("detail", "true");
    query.addQueryItem("metricWind", "km/h");
    query.addQueryItem("metricTemp", QString::fromUtf8("\xC2\xB0") + "C"); // degree sign, UTF-8
    query.addQueryItem("radarRange", "-1");
    url.setQuery(query);
    _view->setUrl(url);
#endif
}

void WeatherMapWidget::OnPostcodeLookup() {
    QString raw = _postcodeEdit->text().trimmed();
    if (raw.isEmpty()) return;
    _postcodeStatusLabel->hide();

    // US ZIP (5 digits, optionally +4) vs UK postcode - free,
    // keyless services: api.postcodes.io for the UK side, Zippopotam.us as its US
    // equivalent (no API key, backed by USPS ZIP centroid data).
    static const QRegularExpression kZipPattern("^\\d{5}(-\\d{4})?$");
    QString clean = raw;
    clean.remove(' ');
    bool isZip = kZipPattern.match(raw).hasMatch();
    QString url = isZip ? QString("https://api.zippopotam.us/us/%1").arg(raw.left(5))
                         : QString("https://api.postcodes.io/postcodes/%1").arg(clean);

    QNetworkReply* reply = _manager.get(QNetworkRequest(QUrl(url)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, isZip, raw] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            _postcodeStatusLabel->setText("Lookup failed");
            _postcodeStatusLabel->show();
            return;
        }
        QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        double lat = 0.0, lon = 0.0;
        bool ok = false;
        if (isZip) {
            QJsonArray places = root["places"].toArray();
            if (!places.isEmpty()) {
                QJsonObject place = places[0].toObject();
                lat = place["latitude"].toString().toDouble(&ok);
                bool lonOk = false;
                lon = place["longitude"].toString().toDouble(&lonOk);
                ok = ok && lonOk;
            }
        } else {
            if (root["status"].toInt() == 200 && root["result"].isObject()) {
                QJsonObject result = root["result"].toObject();
                lat = result["latitude"].toDouble();
                lon = result["longitude"].toDouble();
                ok = true;
            }
        }
        if (!ok) {
            _postcodeStatusLabel->setText("Not found");
            _postcodeStatusLabel->show();
            return;
        }
        QSettings settings;
        settings.setValue("weatherMap/lat", lat);
        settings.setValue("weatherMap/lon", lon);
        settings.setValue("weatherMap/postcode", raw);
        LoadForLocation(lat, lon);
    });
}

void WeatherMapWidget::OnLocationComboSelected(int index) {
    int locIdx = index - 1; // index 0 is the "Quick select..." placeholder
    if (locIdx < 0 || locIdx >= kNamedLocationCount) return;
    const NamedLocation& loc = kNamedLocations[locIdx];

    QSettings settings;
    settings.setValue("weatherMap/lat", loc.lat);
    settings.setValue("weatherMap/lon", loc.lon);
    settings.setValue("weatherMap/postcode", QString());
    _postcodeEdit->clear();
    _postcodeStatusLabel->hide();
    LoadForLocation(loc.lat, loc.lon);
}

} // namespace hl2::gui
