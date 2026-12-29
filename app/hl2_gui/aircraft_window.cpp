#include "aircraft_window.hpp"
#include "window_options_menu.hpp"
#include "theme.hpp"

#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QTableWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#ifdef HL2_ENABLE_LIVE_MAP
#include <QWebEngineSettings>
#include <QWebEngineView>
#endif

#include <algorithm>
#include <chrono>
#include <utility>

#include "contact_distance.hpp"   // ReadHomeLocation

namespace hl2::gui {

namespace {

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

#ifdef HL2_ENABLE_LIVE_MAP
// The same map library and tiles as the program's other maps (live_map.html).
constexpr const char* kPage = R"HTML(<!DOCTYPE html>
<html><head><meta charset="utf-8">
<link rel="stylesheet" href="https://cdnjs.cloudflare.com/ajax/libs/leaflet/1.9.4/leaflet.min.css">
<style>html,body,#map{height:100%;margin:0;background:#0b1118}
.plane{font-size:22px;line-height:22px;color:#ffd400;text-shadow:0 0 3px #000,0 0 3px #000}
.leaflet-tooltip{font:12px sans-serif}
.leaflet-tile-pane{filter:brightness(0.7) saturate(0.8)}</style></head>
<body><div id="map"></div>
<script src="https://cdnjs.cloudflare.com/ajax/libs/leaflet/1.9.4/leaflet.min.js"></script>
<script>
var map = L.map('map', {preferCanvas: true}).setView([54, -3], 5);
L.tileLayer('https://{s}.tile.openstreetmap.org/{z}/{x}/{y}.png', {maxZoom: 19, subdomains: 'abc',
  attribution: '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors'}).addTo(map);
var planes = {}, trails = {}, home = null;
function setHome(lat, lon) {
  if (!home) home = L.circleMarker([lat, lon], {radius: 6, color: '#ff5050'}).addTo(map);
  home.setLatLng([lat, lon]); map.setView([lat, lon], 8);
}
function centre(lat, lon) { map.setView([lat, lon], 8); }
function setPlanes(list) {
  var seen = {};
  list.forEach(function (p) {
    seen[p.id] = true;
    var icon = L.divIcon({className: '', iconSize: [22, 22], iconAnchor: [11, 11],
      html: '<div class="plane" style="transform:rotate(' + (p.hdg - 90) + 'deg)">&#10148;</div>'});
    if (!planes[p.id]) planes[p.id] = L.marker([p.lat, p.lon], {icon: icon}).bindTooltip('', {permanent: true, direction: 'right', offset: [10, 0]}).addTo(map);
    planes[p.id].setLatLng([p.lat, p.lon]).setIcon(icon).setTooltipContent(p.label);
    if (p.trail) {
      if (!trails[p.id]) trails[p.id] = L.polyline([], {color: '#ffd400', weight: 2}).addTo(map);
      trails[p.id].setLatLngs(p.trail);
    }
  });
  Object.keys(planes).forEach(function (id) { if (!seen[id]) { map.removeLayer(planes[id]); delete planes[id]; } });
}
</script></body></html>)HTML";
#endif

} // namespace

AircraftWindow::AircraftWindow(Kind kind, QWidget* parent) : QMainWindow(parent), _kind(kind) {
    const bool ships = kind == Kind::Ships;
    const bool sensors = kind == Kind::Sensors;
    const bool vdl2 = kind == Kind::Vdl2;
    const bool text = kind == Kind::Messages || sensors || vdl2;   // a list of what arrived, no map
    const bool balloons = kind == Kind::Balloons;
    if (balloons) _sonde = std::make_unique<hl2::sonde::Rs41Decoder>();
    if (vdl2) _vdl2 = std::make_unique<hl2::vdl2::Decoder>();
    if (sensors) _sensors = std::make_unique<hl2::sensors::Decoder>();
    setWindowTitle(vdl2 ? "Aircraft Messages (VDL2)" : kind == Kind::Aprs ? "APRS Map (144.800 MHz)" : ships ? "Ship Map (AIS)" : sensors ? "Wireless Sensors (433 MHz)" : text ? "Aircraft Messages (ACARS)" : "Aircraft Map (ADS-B)");
    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    auto* row = new QHBoxLayout();
    _start = new QPushButton("Start", central);
    _start->setToolTip(QString(kind == Kind::Aprs ? "Listens for APRS stations on 144.800 MHz" : ships ? "Listens to ships on 162 MHz" : sensors ? "Listens for wireless sensors on the chosen frequency" : text ? "Listens for aircraft messages on the chosen channel" : "Listens to aircraft on 1090 MHz") + " with the SDRplay receiver. If the main window is connected to it, it is disconnected, and connected again when you press Stop.");
    _status = new QLabel(kind == Kind::Aprs ? "Stopped. Use a 2 m aerial." : ships ? "Stopped. Use a VHF aerial; ships are heard near the coast and rivers." : sensors ? "Stopped. Use a 433 MHz aerial (868 MHz for that band)." : text ? "Stopped. Use a VHF airband aerial." : "Stopped. Use an aerial that works at 1090 MHz.", central);
    row->addWidget(_start);
    if (text) {
        _frequency = new QComboBox(central);
        const QString key = sensors ? "sensors/mhz" : vdl2 ? "vdl2/mhz" : "acars/mhz";
        const std::vector<double> choices = sensors ? std::vector<double>{433.920, 868.300, 868.950, 315.000}
                                                    : vdl2    ? std::vector<double>{136.975, 136.875, 136.775, 136.725}
                                                    : std::vector<double>{131.725, 131.525, 131.825, 131.550, 130.025, 129.125};
        for (const double mhz : choices) _frequency->addItem(QString::number(mhz, 'f', 3) + " MHz", mhz);
        _frequency->setCurrentIndex(std::max(0, _frequency->findData(QSettings().value(key, choices.front()).toDouble())));
        _frequency->setToolTip(sensors ? "Most sensors in Europe use 433.920 or 868 MHz." : vdl2 ? "The VDL2 channel. 136.975 is the busiest in Europe." : "The ACARS channel. 131.725 and 131.525 are the usual ones in Europe.");
        row->addWidget(_frequency);
        connect(_frequency, &QComboBox::activated, this, [this, key](int) {
            QSettings().setValue(key, _frequency->currentData().toDouble());
            if (_radio) _radio->SetFrequencyHz(TuneHz());
        });
    }
    if (balloons) {
        setWindowTitle("Weather Balloons");
        _start->setToolTip("Listens for a weather balloon on the frequency beside this, with the SDRplay receiver. If the main window is connected to it, "
                           "it is disconnected, and connected again when you press Stop.");
        _status->setText("Stopped. Use a UHF aerial, outside or at a window.");
        _balloonMhz = new QDoubleSpinBox(central);
        _balloonMhz->setRange(400.0, 406.0);
        _balloonMhz->setDecimals(3);
        _balloonMhz->setSingleStep(0.01);
        _balloonMhz->setSuffix(" MHz");
        _balloonMhz->setValue(QSettings().value("balloons/mhz", 402.0).toDouble());
        _balloonMhz->setToolTip("The balloon's frequency, to within a few kHz. To find it, listen around 400 to 406 MHz with the spectrum zoomed out for a "
                                "signal that ticks once a second, click it, then open this window.");
        row->addWidget(_balloonMhz);
        connect(_balloonMhz, &QDoubleSpinBox::valueChanged, this, [this](double mhz) {
            QSettings().setValue("balloons/mhz", mhz);
            if (_radio) _radio->SetFrequencyHz(static_cast<std::uint32_t>(mhz * 1e6 + 0.5));
        });
    }
    row->addWidget(_status, 1);
    layout->addLayout(row);

    auto* split = new QSplitter(Qt::Vertical, central);
#ifdef HL2_ENABLE_LIVE_MAP
  if (!text) {
    _map = new QWebEngineView(split);
    _map->setContextMenuPolicy(Qt::NoContextMenu);   // the window's own menu, not the web page's Back / Reload one
    _map->settings()->setAttribute(QWebEngineSettings::LocalContentCanAccessRemoteUrls, true);
    connect(_map, &QWebEngineView::loadFinished, this, [this](bool ok) {
        _mapReady = ok;
        if (const HomePosition home = ReadHomeLocation(); ok && home) {
            _map->page()->runJavaScript(QString("setHome(%1,%2)").arg(home->first).arg(home->second));
            _mapCentred = true;
        }
    });
    _map->setHtml(QString::fromUtf8(kPage), QUrl::fromLocalFile(QCoreApplication::applicationDirPath() + "/"));
    split->addWidget(_map);
  }
#endif
    _table = new QTableWidget(0, 6, split);
    _table->setHorizontalHeaderLabels(ships ? QStringList{"Ship", "MMSI", "Speed (kt)", "Course", "Callsign", "Messages"}
                                            : QStringList{"Flight", "Height (ft)", "Speed (kt)", "Heading", "Climb (ft/min)", "Messages"});
    _table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    if (text) {
        _table->setColumnCount(4);
        _table->setHorizontalHeaderLabels(sensors ? QStringList{"Time", "Sensor", "ID", "Readings"} : QStringList{"Time", "Aircraft", "Label", "Message"});
        _table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        _table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
        _table->setWordWrap(true);
    }
    if (kind == Kind::Aprs) {
        _table->setColumnCount(4);
        _table->setHorizontalHeaderLabels({"Time", "Station", "Via", "Report"});
        _table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        _table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    }
    if (balloons) {
        _table->setHorizontalHeaderLabels({"Balloon", "Height (m)", "Climb (m/s)", "Speed (km/h)", "Position", "Frames"});
        _table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    }
    _table->verticalHeader()->hide();
    _table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _table->setToolTip(balloons ? "Balloons heard since this window was opened." : text || kind == Kind::Aprs ? "Messages received, newest first." : ships ? "Ships heard in the last ten minutes." : "Aircraft heard in the last minute.");
    split->addWidget(_table);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    layout->addWidget(split, 1);
    setCentralWidget(central);
    resize(820, 640);
    // The app's theme, in RX1's accent like the other panels, and the right-click menu.
    EnableWindowOptionsMenu(this, {true, {}, {}, true});
    MarkAsPanel(this);
    setStyleSheet(PanelStyleSheet());

    connect(_start, &QPushButton::clicked, this, &AircraftWindow::StartOrStop);
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &AircraftWindow::Refresh);
    timer->start(1000);
}

AircraftWindow::~AircraftWindow() { Stop(); }

void AircraftWindow::closeEvent(QCloseEvent* event) {
    if (_takingRadio) {   // part way through starting: close it again in a moment
        event->ignore();
        return;
    }
    Stop();
    GiveRadioBack();
    QMainWindow::closeEvent(event);
}

void AircraftWindow::GiveRadioBack() {
    if (std::exchange(_tookRadio, false) && _restoreRadio) _restoreRadio();
}

// VDL2 is received 50 kHz off centre, clear of the receiver's own spike.
std::uint32_t AircraftWindow::TuneHz() const {
    const double hz = _frequency->currentData().toDouble() * 1e6 - (_vdl2 ? hl2::vdl2::Decoder::kOffsetHz : 0.0);
    return static_cast<std::uint32_t>(hz + 0.5);
}

void AircraftWindow::StartOrStop() {
    if (_radio) {
        Stop();
        GiveRadioBack();
        return;
    }
    // Letting go of the radio can wait on a connect with events still running: a second click must not start another one.
    if (_takingRadio) return;
    _takingRadio = true;
    if (_releaseRadio && _releaseRadio()) _tookRadio = true;
    _takingRadio = false;
    const QSettings settings;
    hl2::sdrplay::Config config;
    config.adsb = _kind == Kind::Aircraft || _kind == Kind::Sensors;   // both take the wide 2 MS/s
    config.gainReductionDb = std::clamp(settings.value("radio/sdrplayGainReduction", config.gainReductionDb).toInt(), 20, 59);
    config.lnaState = std::clamp(settings.value("radio/sdrplayLnaState", config.lnaState).toInt(), 0, 9);
    config.antenna = std::clamp(settings.value("radio/sdrplayAntenna", 0).toInt(), 0, 2);
    config.biasTee = settings.value("radio/sdrplayBiasTee", false).toBool();
    config.ppm = std::clamp(settings.value("radio/sdrplayPpm", 0).toInt(), -200, 200);
    config.fmNotch = settings.value("radio/sdrplayFmNotch", false).toBool();
    config.dabNotch = settings.value("radio/sdrplayDabNotch", false).toBool();
    auto radio = std::make_unique<hl2::sdrplay::Receiver>(config);
    std::string error;
    bool started = radio->Open(&error);
    if (started) {
        radio->SetFrequencyHz(_balloonMhz                 ? static_cast<std::uint32_t>(_balloonMhz->value() * 1e6 + 0.5)
                              : _kind == Kind::Aprs       ? 144800000u
                              : _kind == Kind::Ships      ? static_cast<std::uint32_t>(hl2::ais::kCentreHz)
                              : _frequency             ? TuneHz()
                                                        : 1090000000u);
        started = radio->Start([this](const std::vector<hl2::protocol2::IqSampleF>& s) {
            std::lock_guard lock(_mutex);
            if (_sonde) _sonde->Feed(s, _sondeNew);
            else if (_kind == Kind::Aprs) _aprs.Feed(s, _packets);
            else if (_kind == Kind::Ships) _ais.Feed(s, Now());
            else if (_kind == Kind::Messages) _acars.Feed(s, _new);
            else if (_vdl2) _vdl2->Feed(s, _new);
            else if (_sensors) {
                std::vector<hl2::sensors::Reading> readings;
                _sensors->Feed(s, readings);
                for (auto& r : readings) _new.push_back({std::move(r.model), std::move(r.id), std::move(r.values)});
            }
            else _decoder.Feed(s, Now());
        }, &error);
    }
    if (!started) {
        radio.reset();
        _status->setText(QString::fromStdString(error));
        GiveRadioBack();
        return;
    }
    _radio = std::move(radio);
    _start->setText("Stop");
    _status->setText(_balloonMhz ? "Listening for a balloon..." : _kind == Kind::Aprs ? "Listening on 144.800 MHz..." : _kind == Kind::Ships ? "Listening for ships..." : _frequency ? "Listening..." : "Listening on 1090 MHz...");
}

void AircraftWindow::Stop() {
    _radio.reset();
    _start->setText("Start");
    _status->setText("Stopped.");
}

void AircraftWindow::RefreshAprs() {
    std::vector<hl2::aprs::Packet> fresh;
    {
        std::lock_guard lock(_mutex);
        fresh.swap(_packets);
    }
    if (fresh.empty()) return;
    for (const auto& p : fresh) {
        _table->insertRow(0);
        const QString cells[] = {QDateTime::currentDateTime().toString("HH:mm:ss"), QString::fromStdString(p.from), QString::fromStdString(p.via),
                                 QString::fromStdString(p.info)};
        for (int column = 0; column < 4; ++column) _table->setItem(0, column, new QTableWidgetItem(cells[column]));
        if (p.position) _stations[p.from] = *p.position;
    }
    while (_table->rowCount() > 500) _table->removeRow(_table->rowCount() - 1);
    QJsonArray marks;
    for (const auto& [call, position] : _stations) {
        const QString name = QString::fromStdString(call);
        marks.append(QJsonObject{{"id", name}, {"lat", position.latitude}, {"lon", position.longitude}, {"hdg", 0}, {"label", name.toHtmlEscaped()}});
    }
    ShowOnMap(marks);
}

void AircraftWindow::SuggestBalloonFrequency(double mhz) {
    if (_balloonMhz && !_radio && mhz >= 400.0 && mhz <= 406.0) _balloonMhz->setValue(mhz);
}

void AircraftWindow::RefreshBalloons() {
    std::vector<hl2::sonde::Report> fresh;
    {
        std::lock_guard lock(_mutex);
        fresh.swap(_sondeNew);
    }
    if (fresh.empty()) return;
    for (const auto& r : fresh) {
        Balloon& balloon = _balloons[r.serial];
        ++balloon.frames;
        // A frame without a position keeps the last one known.
        const hl2::sonde::Report before = balloon.last;
        balloon.last = r;
        if (!r.hasPosition && before.hasPosition) {
            balloon.last = before;
            balloon.last.frame = r.frame;
        }
        if (r.hasPosition) balloon.trail.emplace_back(r.latitude, r.longitude);
        if (balloon.trail.size() > 4000) balloon.trail.erase(balloon.trail.begin(), balloon.trail.begin() + 1000);
    }
    _status->setText(QString("Receiving %1. %2 satellites, battery %3 V.")
                         .arg(QString::fromStdString(fresh.back().serial).toHtmlEscaped())
                         .arg(fresh.back().satellites)
                         .arg(fresh.back().batteryV, 0, 'f', 1));
    _table->setRowCount(static_cast<int>(_balloons.size()));
    QJsonArray marks;
    int row = 0;
    for (const auto& [serial, balloon] : _balloons) {
        const auto& r = balloon.last;
        const QString name = QString::fromStdString(serial);
        const QString cells[] = {name,
                                 r.hasPosition ? QString::number(r.altitudeM, 'f', 0) : QString(),
                                 r.hasPosition ? QString::number(r.climbMs, 'f', 1) : QString(),
                                 r.hasPosition ? QString::number(r.speedMs * 3.6, 'f', 0) : QString(),
                                 r.hasPosition ? QString("%1, %2").arg(r.latitude, 0, 'f', 5).arg(r.longitude, 0, 'f', 5) : QString("waiting for GPS"),
                                 QString::number(balloon.frames)};
        for (int column = 0; column < 6; ++column) {
            if (!_table->item(row, column)) _table->setItem(row, column, new QTableWidgetItem);
            _table->item(row, column)->setText(cells[column]);
        }
        ++row;
        if (!r.hasPosition) continue;
        QJsonArray trail;
        for (const auto& [lat, lon] : balloon.trail) trail.append(QJsonArray{lat, lon});
        marks.append(QJsonObject{{"id", name}, {"lat", r.latitude}, {"lon", r.longitude}, {"hdg", r.headingDeg}, {"trail", trail},
                                 {"label", name.toHtmlEscaped() + " " + QString::number(r.altitudeM, 'f', 0) + " m"}});
    }
    ShowOnMap(marks);
}

void AircraftWindow::Refresh() {
    if (_sonde) {
        RefreshBalloons();
        return;
    }
    if (_kind == Kind::Aprs) {
        RefreshAprs();
        return;
    }
    if (_frequency) {
        RefreshMessages();
        return;
    }
    if (_kind == Kind::Ships) {
        RefreshShips();
        return;
    }
    std::vector<hl2::adsb::Aircraft> list;
    std::uint64_t messages = 0;
    {
        std::lock_guard lock(_mutex);
        list = _decoder.Snapshot(Now());
        messages = _decoder.Messages();
    }
    if (_radio) _status->setText(QString("Listening on 1090 MHz. %1 aircraft, %2 messages so far.").arg(list.size()).arg(messages));

    _table->setRowCount(static_cast<int>(list.size()));
    QJsonArray planes;
    for (int row = 0; row < static_cast<int>(list.size()); ++row) {
        const auto& a = list[static_cast<std::size_t>(row)];
        const QString id = QString("%1").arg(a.icao, 6, 16, QChar('0')).toUpper();
        const QString name = a.callsign.empty() ? id : QString::fromStdString(a.callsign);
        const QString cells[] = {name,
                                 a.hasAltitude ? QString::number(a.altitudeFt) : QString(),
                                 a.hasVelocity ? QString::number(a.speedKt, 'f', 0) : QString(),
                                 a.hasVelocity ? QString::number(a.headingDeg, 'f', 0) : QString(),
                                 a.hasVelocity ? QString::number(a.verticalFtPerMin) : QString(),
                                 QString::number(a.messages)};
        for (int column = 0; column < 6; ++column) {
            if (!_table->item(row, column)) _table->setItem(row, column, new QTableWidgetItem);
            _table->item(row, column)->setText(cells[column]);
        }
        if (!a.hasPosition) continue;
        planes.append(QJsonObject{{"id", id}, {"lat", a.latitude}, {"lon", a.longitude}, {"hdg", a.headingDeg},
                                  {"label", a.hasAltitude ? name + " " + QString::number(a.altitudeFt) + " ft" : name}});
    }
    ShowOnMap(planes);
}

void AircraftWindow::RefreshShips() {
    std::vector<hl2::ais::Ship> list;
    std::uint64_t messages = 0;
    {
        std::lock_guard lock(_mutex);
        list = _ais.Snapshot(Now());
        messages = _ais.Messages();
    }
    if (_radio) _status->setText(QString("Listening for ships. %1 heard, %2 messages so far.").arg(list.size()).arg(messages));
    _table->setRowCount(static_cast<int>(list.size()));
    QJsonArray marks;
    for (int row = 0; row < static_cast<int>(list.size()); ++row) {
        const auto& s = list[static_cast<std::size_t>(row)];
        const QString id = QString::number(s.mmsi);
        const QString name = s.name.empty() ? id : QString::fromStdString(s.name);
        const QString cells[] = {name, id,
                                 s.hasSpeed ? QString::number(s.speedKt, 'f', 1) : QString(),
                                 s.hasCourse ? QString::number(s.courseDeg, 'f', 0) : QString(),
                                 QString::fromStdString(s.callsign), QString::number(s.messages)};
        for (int column = 0; column < 6; ++column) {
            if (!_table->item(row, column)) _table->setItem(row, column, new QTableWidgetItem);
            _table->item(row, column)->setText(cells[column]);
        }
        if (s.hasPosition) marks.append(QJsonObject{{"id", id}, {"lat", s.latitude}, {"lon", s.longitude}, {"hdg", s.courseDeg}, {"label", name.toHtmlEscaped()}});
    }
    ShowOnMap(marks);
}

void AircraftWindow::RefreshMessages() {
    std::vector<hl2::acars::Message> fresh;
    {
        std::lock_guard lock(_mutex);
        fresh.swap(_new);
        if (_vdl2 && _radio) _status->setText(QString("Listening. %1 radio frames received.").arg(_vdl2->Frames()));
    }
    for (const auto& m : fresh) {
        _table->insertRow(0);
        const QString cells[] = {QDateTime::currentDateTime().toString("HH:mm:ss"), QString::fromStdString(m.aircraft), QString::fromStdString(m.label),
                                 QString::fromStdString(m.text)};
        for (int column = 0; column < 4; ++column) _table->setItem(0, column, new QTableWidgetItem(cells[column]));
        _table->resizeRowToContents(0);
    }
    while (_table->rowCount() > 500) _table->removeRow(_table->rowCount() - 1);
}

void AircraftWindow::ShowOnMap(const QJsonArray& planes) {
#ifdef HL2_ENABLE_LIVE_MAP
    if (!_map || !_mapReady) return;
    if (!_mapCentred && !planes.isEmpty()) {   // no home position set: centre on the first aircraft found
        const QJsonObject first = planes.first().toObject();
        _map->page()->runJavaScript(QString("centre(%1,%2)").arg(first["lat"].toDouble()).arg(first["lon"].toDouble()));
        _mapCentred = true;
    }
    _map->page()->runJavaScript("setPlanes(" + QString::fromUtf8(QJsonDocument(planes).toJson(QJsonDocument::Compact)) + ")");
#endif
}

} // namespace hl2::gui
