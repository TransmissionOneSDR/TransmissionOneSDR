#include "heard_window.hpp"
#include "window_options_menu.hpp"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QActionGroup>
#include <QContextMenuEvent>
#include <QLabel>
#include <QMenu>
#include <map>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QTableWidget>
#include <QTimeZone>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "hl2/logbook/geo_math.hpp"
#include "hl2/logbook/map_projection.hpp"
#include "hl2/logbook/world_outline.hpp"
#include "theme.hpp"
#include "world_terrain.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

namespace {

constexpr qint64 kMinSecondsBetweenFetches = 5 * 60;   // PSK Reporter asks clients not to query more often than every five minutes

std::optional<std::pair<double, double>> HomeFromSettings() {
    QSettings settings;
    if (settings.contains("stats/homeLat") && settings.contains("stats/homeLon")) {
        return std::make_pair(settings.value("stats/homeLat").toDouble(), settings.value("stats/homeLon").toDouble());
    }
    return std::nullopt;
}

QColor SnrColor(bool hasSnr, int snr) {
    if (!hasSnr) return QColor(200, 200, 200);
    if (snr >= 0) return QColor(60, 255, 60);
    if (snr >= -10) return QColor(255, 220, 0);
    if (snr >= -18) return QColor(255, 140, 0);
    return QColor(255, 70, 70);
}

}  // namespace

// ------------------------------------------------------------------ map

HeardMapWidget::HeardMapWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(360, 180);
    _terrain = SharedWorldTerrainSmall();
    _look = std::clamp(QSettings().value("heard/look", 0).toInt(), 0, 2);
    setToolTip("Where you have been heard. Right-click to choose the look: world map, reach rings (distance and direction from you) or band summary (reports and farthest station per band).");
}

void HeardMapWidget::SetLook(int look) {
    look = std::clamp(look, 0, 2);
    if (look == _look) return;
    _look = look;
    QSettings().setValue("heard/look", look);
    update();
}

void HeardMapWidget::contextMenuEvent(QContextMenuEvent* event) {
    QMenu menu(this);
    QMenu* sub = menu.addMenu("Where I'm Heard look");
    auto* group = new QActionGroup(sub);
    const char* names[] = {"World map", "Reach rings", "Band summary"};
    for (int i = 0; i < 3; ++i) {
        QAction* a = sub->addAction(names[i], this, [this, i] { SetLook(i); });
        a->setCheckable(true);
        a->setChecked(i == _look);
        group->addAction(a);
    }
    menu.exec(event->globalPos());
}

void HeardMapWidget::PaintRings(QPainter& p) {
    const int w = width(), h = height();
    p.fillRect(rect(), QColor(14, 22, 34));
    const QFontMetrics fm = p.fontMetrics();
    if (!_home) {
        p.setPen(QColor(220, 220, 220));
        p.drawText(rect().adjusted(12, 12, -12, -12), Qt::AlignCenter | Qt::TextWordWrap, "Set your location in Settings > Display > Location to see the reach rings.");
        return;
    }
    double farthest = 0.0;
    for (const Point& pt : _points) farthest = std::max(farthest, pt.km);
    double ring = 500.0;
    for (double step : {500.0, 1000.0, 2000.0, 5000.0, 10000.0}) { ring = step; if (farthest <= step * 4) break; }
    const double outer = std::max(1.0, std::ceil(std::max(farthest, ring) / ring) * ring);
    const QPointF c(w / 2.0, h / 2.0 - 4);
    const double radius = std::min(w, h) / 2.0 - fm.height() * 2 - 6;
    for (double km = ring; km <= outer + 0.1; km += ring) {
        const double r = radius * km / outer;
        p.setPen(QPen(QColor(255, 255, 255, 55), 1));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, r, r);
        p.setPen(QColor(150, 165, 185));
        p.drawText(QPointF(c.x() + r * 0.7071 + 3, c.y() - r * 0.7071 - 2), QString("%1 km").arg(static_cast<int>(km)));   // at 45 degrees, clear of the N marker
    }
    p.setPen(QPen(QColor(255, 255, 255, 45), 1));
    p.drawLine(QPointF(c.x(), c.y() - radius), QPointF(c.x(), c.y() + radius));
    p.drawLine(QPointF(c.x() - radius, c.y()), QPointF(c.x() + radius, c.y()));
    p.setPen(QColor(200, 210, 225));
    p.drawText(QRectF(c.x() - 20, c.y() - radius - fm.height() - 4, 40, fm.height()), Qt::AlignCenter, "N");
    p.drawText(QRectF(c.x() - 20, c.y() + radius + 2, 40, fm.height()), Qt::AlignCenter, "S");
    p.drawText(QRectF(c.x() + radius + 4, c.y() - fm.height() / 2.0, 20, fm.height()), Qt::AlignCenter, "E");
    p.drawText(QRectF(c.x() - radius - 24, c.y() - fm.height() / 2.0, 20, fm.height()), Qt::AlignCenter, "W");
    for (const Point& pt : _points) {
        const double a = pt.bearing * 3.14159265358979 / 180.0, r = radius * std::min(pt.km, outer) / outer;
        p.setPen(QPen(QColor(0, 0, 0, 160), 1));
        p.setBrush(SnrColor(pt.hasSnr, pt.snr));
        p.drawEllipse(QPointF(c.x() + r * std::sin(a), c.y() - r * std::cos(a)), 4.0, 4.0);
    }
    p.setPen(QPen(Qt::white, 2));
    p.setBrush(QColor(255, 60, 60));
    p.drawEllipse(c, 6.0, 6.0);
    p.setPen(QColor(220, 220, 220));
    p.drawText(8, h - 8, "Red: you.  Distance from the centre, direction as on a compass.  Green strong, red weak.");
}

namespace {
// 160 m first, then down in wavelength to the VHF bands; anything unknown last.
int BandRank(const QString& name) {
    static const QStringList order{"160m", "80m", "60m", "40m", "30m", "20m", "17m", "15m", "12m", "11m", "10m", "6m", "2m"};
    const int index = static_cast<int>(order.indexOf(name));
    return index < 0 ? static_cast<int>(order.size()) : index;
}
}  // namespace

void HeardMapWidget::SetBandCounts(std::vector<std::pair<QString, int>> counts) {
    _bandCounts = std::move(counts);
    if (_look == 2) update();
}

void HeardMapWidget::PaintBands(QPainter& p) {
    const int w = width(), h = height();
    p.fillRect(rect(), QColor(14, 22, 34));
    const QFontMetrics fm = p.fontMetrics();
    struct Sum { QString name; int count = 0; double best = 0.0; };
    std::vector<Sum> bands;
    const auto find = [&bands](const QString& name) -> Sum& {
        for (Sum& s : bands) if (s.name == name) return s;
        bands.push_back({name, 0, 0.0});
        return bands.back();
    };
    for (const auto& [name, count] : _bandCounts) find(name.isEmpty() ? QString("?") : name).count = count;
    for (const Point& pt : _points) {
        Sum& s = find(pt.band.isEmpty() ? QString("?") : pt.band);
        if (_bandCounts.empty()) ++s.count;   // no totals given: count what is plotted
        s.best = std::max(s.best, pt.km);
    }
    std::stable_sort(bands.begin(), bands.end(), [](const Sum& a, const Sum& b) { return BandRank(a.name) < BandRank(b.name); });
    int most = 1;
    for (const Sum& s : bands) most = std::max(most, s.count);
    if (bands.empty()) {
        p.setPen(QColor(220, 220, 220));
        p.drawText(rect(), Qt::AlignCenter, "No reports yet.");
        return;
    }
    const int room = h - 16 - fm.height() - 4;
    const int minRow = fm.height() + 2;
    const int fitting = std::max(1, room / minRow);
    const int shown = std::min<int>(static_cast<int>(bands.size()), fitting);
    const int hidden = static_cast<int>(bands.size()) - shown;
    const int rows = shown + (hidden > 0 ? 1 : 0);   // one row is the "+N more" line
    const int rowH = std::max(minRow, std::min(34, room / rows));
    const int tag = fm.horizontalAdvance("160m  "), tail = fm.horizontalAdvance("99999 km  ") + fm.horizontalAdvance("9999 ");
    const double track = std::max(30, w - 16 - tag - tail);
    int y = 8;
    for (int i = 0; i < shown; ++i) {
        const Sum& s = bands[static_cast<size_t>(i)];
        const QString& name = s.name;
        p.setPen(QColor(200, 210, 225));
        p.drawText(QRect(8, y, tag, rowH), Qt::AlignLeft | Qt::AlignVCenter, name);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(40, 50, 66));
        p.drawRoundedRect(QRectF(8 + tag, y + rowH * 0.25, track, rowH * 0.5), 4, 4);
        p.setBrush(QColor(60, 200, 110));
        p.drawRoundedRect(QRectF(8 + tag, y + rowH * 0.25, std::max(4.0, track * s.count / most), rowH * 0.5), 4, 4);
        p.setPen(QColor(220, 220, 220));
        p.drawText(QRect(static_cast<int>(8 + tag + track + 6), y, tail, rowH), Qt::AlignLeft | Qt::AlignVCenter,
                   _home && s.best > 0.0 ? QString("%1   %2 km").arg(s.count).arg(static_cast<int>(s.best)) : QString::number(s.count));
        y += rowH;
    }
    if (hidden > 0) {
        p.setPen(QColor(150, 165, 185));
        p.drawText(QRect(8, y, w - 16, rowH), Qt::AlignLeft | Qt::AlignVCenter, QString("+ %1 more bands (make this larger to see them)").arg(hidden));
    }
    p.setPen(QColor(150, 165, 185));
    p.drawText(8, h - 8, "Reports per band, and the farthest station that heard you on it.");
}

void HeardMapWidget::SetHome(std::optional<std::pair<double, double>> home) {
    _home = home;
    update();
}

void HeardMapWidget::SetPoints(std::vector<Point> points) {
    _points = std::move(points);
    update();
}

void HeardMapWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    if (_look == 1) { PaintRings(p); return; }
    if (_look == 2) { PaintBands(p); return; }
    p.fillRect(rect(), QColor(14, 22, 34));
    const int w = width(), h = height();
    if (!_terrain.isNull()) {
        p.setOpacity(0.55);
        p.drawImage(rect(), _terrain);
        p.setOpacity(1.0);
    } else {
        p.setPen(QPen(QColor(90, 120, 150), 1));
        for (const auto& polygon : hl2::logbook::WorldOutlinePolygons()) {
            QPolygonF poly;
            for (const auto& pt : polygon) {
                const auto xy = hl2::logbook::LonLatToPixel(pt.lon, pt.lat, w, h);
                poly << QPointF(xy.first, xy.second);
            }
            p.drawPolyline(poly);
        }
    }
    auto toPoint = [&](double lat, double lon) {
        const auto xy = hl2::logbook::LonLatToPixel(lon, lat, w, h);
        return QPointF(xy.first, xy.second);
    };
    if (_home) {
        p.setPen(QPen(QColor(255, 255, 255, 70), 1));
        for (const Point& pt : _points) {
            QPainterPath path;
            bool first = true;
            for (int i = 0; i <= 24; ++i) {
                const auto mid = hl2::logbook::GreatCircleIntermediatePoint(_home->first, _home->second, pt.lat, pt.lon, i / 24.0);
                const QPointF q = toPoint(mid.lat, mid.lon);
                if (first) { path.moveTo(q); first = false; }
                else if (std::abs(q.x() - path.currentPosition().x()) > w / 2.0) path.moveTo(q);   // do not draw across the antimeridian
                else path.lineTo(q);
            }
            p.drawPath(path);
        }
    }
    for (const Point& pt : _points) {
        p.setPen(QPen(QColor(0, 0, 0, 160), 1));
        p.setBrush(SnrColor(pt.hasSnr, pt.snr));
        p.drawEllipse(toPoint(pt.lat, pt.lon), 4.0, 4.0);
    }
    if (_home) {
        const QPointF q = toPoint(_home->first, _home->second);
        p.setPen(QPen(Qt::white, 2));
        p.setBrush(QColor(255, 60, 60));
        p.drawEllipse(q, 6.0, 6.0);
    }
    p.setPen(QColor(220, 220, 220));
    p.drawText(8, h - 8, _home ? "Red: your station.  Dots: stations that reported you (green strong, red weak)."
                              : "Set your location in Settings > Display > Location to see your station and the distances.");
}

// ---------------------------------------------------------------- window

HeardWindow::HeardWindow(QWidget* parent) : QMainWindow(parent), _network(new QNetworkAccessManager(this)) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true});   // right-click: this window's tick boxes and drop-downs
    OfferHudInOptionsMenu(this, "heard");
    setWindowTitle("Transmission One SDR - Where I'm Heard");
    MarkAsPanel(this);
    setStyleSheet(PanelStyleSheet());
    resize(900, 620);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    auto* controls = new QHBoxLayout();
    QSettings settings;
    controls->addWidget(new QLabel("Callsign:", central));
    _callEdit = new QLineEdit(central);
    _callEdit->setMaximumWidth(120);
    _callEdit->setText(settings.value("heard/callsign", settings.value("dxcluster/hamCallsign").toString()).toString().toUpper());
    controls->addWidget(_callEdit);
    _periodCombo = new QComboBox(central);
    _periodCombo->addItem("Last hour", 3600);
    _periodCombo->addItem("Last 6 hours", 6 * 3600);
    _periodCombo->addItem("Last 24 hours", 24 * 3600);
    _periodCombo->setCurrentIndex(std::max(0, _periodCombo->findData(settings.value("heard/periodSeconds", 3600).toInt())));
    _periodCombo->setProperty("optionsMenuText", "How far back");
    MoveToOptionsMenu(_periodCombo);
    _bandCombo = new QComboBox(central);
    _bandCombo->addItem("All bands", QString());
    for (const char* band : {"160m", "80m", "60m", "40m", "30m", "20m", "17m", "15m", "12m", "10m", "6m", "2m"}) _bandCombo->addItem(band, QString(band));
    _bandCombo->setProperty("optionsMenuText", "Band");
    MoveToOptionsMenu(_bandCombo);
    _refreshButton = new QPushButton("Refresh", central);
    MoveToOptionsMenu(_refreshButton);
    _autoCheck = new QCheckBox("Refresh every 5 minutes", central);
    _autoCheck->setChecked(settings.value("heard/auto", false).toBool());
    MoveToOptionsMenu(_autoCheck);
    auto* optionsLine = new QLabel(central);
    controls->addWidget(optionsLine);
    controls->addStretch(1);
    const auto showOptions = [this, optionsLine] {
        optionsLine->setText(QString("%1, %2%3 - right-click for options")
                                 .arg(_periodCombo->currentText(), _bandCombo->currentText(), _autoCheck->isChecked() ? ", refreshing every 5 minutes" : ""));
    };
    connect(_periodCombo, &QComboBox::currentIndexChanged, this, showOptions);
    connect(_bandCombo, &QComboBox::currentIndexChanged, this, showOptions);
    connect(_autoCheck, &QCheckBox::toggled, this, showOptions);
    showOptions();
    layout->addLayout(controls);

    _status = new QLabel("Right-click and choose Refresh to see who has heard you. Reports come from PSK Reporter (digital modes and any other mode it collects).", central);
    _status->setWordWrap(true);
    _status->setTextFormat(Qt::PlainText);   // it shows callsigns from PSK Reporter
    layout->addWidget(_status);

    auto* split = new QSplitter(Qt::Vertical, central);
    _map = new HeardMapWidget(split);
    _map->SetHome(HomeFromSettings());
    split->addWidget(_map);
    _table = new QTableWidget(0, 8, split);
    _table->setHorizontalHeaderLabels({"Time (UTC)", "Heard by", "Locator", "Band", "Mode", "SNR dB", "Distance km", "Bearing"});
    _table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _table->setSelectionBehavior(QAbstractItemView::SelectRows);
    _table->verticalHeader()->setVisible(false);
    _table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    split->addWidget(_table);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    layout->addWidget(split, 1);
    setCentralWidget(central);

    _timer = new QTimer(this);
    _timer->setInterval(1000);
    connect(_timer, &QTimer::timeout, this, [this] {
        if (!isVisible() && !(_hudSeen.isValid() && _hudSeen.secsTo(QDateTime::currentDateTime()) <= 5)) {   // neither the window nor its HUD is up
            _timer->stop();
            return;
        }
        UpdateRefreshButton();
        if (_autoCheck->isChecked() && !_fetching && (!_lastFetch.isValid() || _lastFetch.secsTo(QDateTime::currentDateTime()) >= kMinSecondsBetweenFetches)) Refresh(false);
    });
    connect(_refreshButton, &QPushButton::clicked, this, [this] { Refresh(true); });
    connect(_autoCheck, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("heard/auto", on); });
    connect(_periodCombo, &QComboBox::currentIndexChanged, this, [this](int) { QSettings().setValue("heard/periodSeconds", _periodCombo->currentData().toInt()); });
    connect(_bandCombo, &QComboBox::currentIndexChanged, this, [this](int) { Rebuild(); });
    connect(_network, &QNetworkAccessManager::finished, this, &HeardWindow::OnFinished);

    if (settings.contains("heardWindow/geometry")) restoreGeometry(settings.value("heardWindow/geometry").toByteArray());
    KeepOnAScreen(this);
}

void HeardWindow::UpdateRefreshButton() {
    if (_fetching) { _refreshButton->setEnabled(false); _refreshButton->setText("Asking..."); return; }
    const qint64 wait = _lastFetch.isValid() ? kMinSecondsBetweenFetches - _lastFetch.secsTo(QDateTime::currentDateTime()) : 0;
    _refreshButton->setEnabled(wait <= 0);
    _refreshButton->setText(wait > 0 ? QString("Refresh (%1:%2)").arg(wait / 60).arg(wait % 60, 2, 10, QChar('0')) : QString("Refresh"));
}

void HeardWindow::Refresh(bool manual) {
    const QString call = _callEdit->text().trimmed().toUpper();
    if (call.isEmpty()) {
        _status->setText("Type your callsign first.");
        return;
    }
    if (_fetching) return;
    if (_lastFetch.isValid() && _lastFetch.secsTo(QDateTime::currentDateTime()) < kMinSecondsBetweenFetches) {
        if (manual) _status->setText("PSK Reporter asks for at least five minutes between questions - please wait; the right-click menu shows the countdown.");
        return;
    }
    QSettings().setValue("heard/callsign", call);
    QUrl url("https://retrieve.pskreporter.info/query");
    QUrlQuery query;
    query.addQueryItem("senderCallsign", call);
    query.addQueryItem("flowStartSeconds", QString::number(-_periodCombo->currentData().toInt()));
    query.addQueryItem("rronly", "1");
    query.addQueryItem("appcontact", "TransmissionOneSDR");
    url.setQuery(query);
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "TransmissionOneSDR/0.1 (where I'm heard)");
    request.setTransferTimeout(30000);
    _fetching = true;
    _lastFetch = QDateTime::currentDateTime();
    _status->setText("Asking PSK Reporter...");
    UpdateRefreshButton();
    _network->get(request);
}

void HeardWindow::OnFinished(QNetworkReply* reply) {
    reply->deleteLater();
    _fetching = false;
    if (reply->error() != QNetworkReply::NoError) {
        _status->setText(QString("Could not reach PSK Reporter (%1). Try again in a few minutes.").arg(reply->errorString()));
        UpdateRefreshButton();
        return;
    }
    const QByteArray body = reply->readAll();
    _reports = hl2::logbook::ParsePskReporterReports(std::string_view(body.constData(), static_cast<size_t>(body.size())));
    std::sort(_reports.begin(), _reports.end(), [](const auto& a, const auto& b) { return a.timeUnix > b.timeUnix; });
    Rebuild();
    UpdateRefreshButton();
}

void HeardWindow::Rebuild() {
    const auto home = HomeFromSettings();
    _map->SetHome(home);
    const QString bandFilter = _bandCombo->currentData().toString();
    std::vector<HeardMapWidget::Point> points;
    struct Row { const hl2::logbook::HeardReport* r; QString band; double km; double bearing; bool hasPos; double lat, lon; };
    std::vector<Row> rows;
    double farthest = 0.0;
    QString farthestCall;
    QSet<QString> stations;
    for (const auto& r : _reports) {
        const QString band = QString::fromStdString(hl2::logbook::HeardBandName(r.frequencyHz));
        if (!bandFilter.isEmpty() && band != bandFilter) continue;
        Row row{&r, band, 0.0, 0.0, false, 0.0, 0.0};
        if (const auto centre = hl2::logbook::MaidenheadCentre(r.receiverLocator)) {
            row.hasPos = true;
            row.lat = centre->first;
            row.lon = centre->second;
            if (home) {
                row.km = hl2::logbook::HaversineKm(home->first, home->second, row.lat, row.lon);
                row.bearing = hl2::logbook::InitialBearingDeg(home->first, home->second, row.lat, row.lon);
                if (row.km > farthest) { farthest = row.km; farthestCall = QString::fromStdString(r.receiverCall); }
            }
            HeardMapWidget::Point pt;
            pt.lat = row.lat;
            pt.lon = row.lon;
            pt.hasSnr = r.snrDb.has_value();
            pt.snr = r.snrDb.value_or(0);
            pt.label = QString::fromStdString(r.receiverCall);
            pt.band = band;
            pt.km = row.km;
            pt.bearing = row.bearing;
            points.push_back(pt);
        }
        stations.insert(QString::fromStdString(r.receiverCall));
        rows.push_back(row);
    }
    _map->SetPoints(std::move(points));
    {
        std::map<QString, int> perBand;
        for (const Row& row : rows) ++perBand[row.band];
        _map->SetBandCounts({perBand.begin(), perBand.end()});
    }
    const int shownRows = static_cast<int>(std::min<size_t>(rows.size(), 1500));   // a busy 24 hours can be thousands of lines; the newest 1500 are listed (the map and the totals use all)
    _table->setRowCount(shownRows);
    for (int i = 0; i < shownRows; ++i) {
        const Row& row = rows[static_cast<size_t>(i)];
        const auto& r = *row.r;
        const QStringList cells = {QDateTime::fromSecsSinceEpoch(r.timeUnix, QTimeZone::UTC).toString("MM-dd HH:mm"), QString::fromStdString(r.receiverCall),
                                   QString::fromStdString(r.receiverLocator), row.band, QString::fromStdString(r.mode),
                                   r.snrDb ? QString::number(*r.snrDb) : QString("-"),
                                   row.hasPos && home ? QString::number(std::llround(row.km)) : QString("-"),
                                   row.hasPos && home ? QString("%1\xC2\xB0").arg(std::llround(row.bearing)) : QString("-")};
        for (int c = 0; c < cells.size(); ++c) {
            auto* item = new QTableWidgetItem(cells[c]);
            if (c != 1) item->setTextAlignment(Qt::AlignCenter);
            _table->setItem(i, c, item);
        }
    }
    if (_reports.empty()) {
        _status->setText("No reports in that period. Reports appear when someone's receiver decodes you (FT8, FT4, WSPR ...) - transmit first, then check again.");
    } else {
        QString text = QString("%1 reports from %2 stations").arg(rows.size()).arg(stations.size());
        if (farthest > 0.0) text += QString("; farthest %1 km (%2)").arg(std::llround(farthest)).arg(farthestCall);
        text += QString(". Updated %1.").arg(_lastFetch.toString("HH:mm:ss"));
        _status->setText(text);
    }
}

int HeardWindow::RowCount() const { return _table->rowCount(); }

QStringList HeardWindow::RowCells(int row) const {
    QStringList cells;
    for (int c = 0; c < _table->columnCount(); ++c) cells << (_table->item(row, c) ? _table->item(row, c)->text() : QString());
    return cells;
}

QString HeardWindow::StatusText() const { return _status->text(); }
QString HeardWindow::RefreshText() const { return _refreshButton->text(); }
void HeardWindow::RefreshNow() { Refresh(true); }

void HeardWindow::HudHeartbeat() {
    _hudSeen = QDateTime::currentDateTime();
    if (!_timer->isActive()) {
        _timer->start();
        UpdateRefreshButton();
    }
}

void HeardWindow::ReloadHome() { _map->SetHome(HomeFromSettings()); }

void HeardWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    ReloadHome();
    if (!event->spontaneous())   // opened, not restored from minimised (that keeps what was being typed); the PSK map may have changed it
        _callEdit->setText(QSettings().value("heard/callsign", _callEdit->text()).toString().toUpper());
    _timer->start();
    UpdateRefreshButton();
}

void HeardWindow::closeEvent(QCloseEvent* event) {
    QSettings().setValue("heardWindow/geometry", saveGeometry());
    // (the timer stops itself once neither this window nor its HUD is up)
    event->ignore();
    hide();
}

} // namespace hl2::gui
