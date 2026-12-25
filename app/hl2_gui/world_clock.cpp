#include "world_clock.hpp"
#include "contact_time.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <numbers>
#include <utility>

#include <QActionGroup>
#include <QContextMenuEvent>
#include <QHash>
#include <QInputDialog>
#include <QLocale>
#include <QMap>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <QSettings>
#include <QStringList>
#include <QTimeZone>
#include <QTimer>

#include "hl2/logbook/geo_math.hpp"
#include "theme.hpp"

namespace hl2::gui {
namespace {

const QString kPlacesKey = QStringLiteral("worldClock/places");
const QColor kRim(110, 110, 118), kAmber(255, 176, 0), kDim(154, 154, 162), kMinute(85, 85, 85);

const std::vector<WorldPlace>& StartingPlaces() {
    static const std::vector<WorldPlace> places{{QStringLiteral("UTC"), "UTC"},
                                                {QStringLiteral("London"), "Europe/London"},
                                                {QStringLiteral("New York"), "America/New_York"},
                                                {QStringLiteral("Los Angeles"), "America/Los_Angeles"},
                                                {QStringLiteral("Tokyo"), "Asia/Tokyo"},
                                                {QStringLiteral("Sydney"), "Australia/Sydney"}};
    return places;
}

// Kept: making a QTimeZone reads Windows' zone data, and every clock face asked for its zone several times a second.
// A copy is cheap (the zone data is shared); the lock is because a face can be made away from the GUI thread.
QTimeZone CachedZone(const QByteArray& id) {
    static std::mutex lock;
    static QHash<QByteArray, QTimeZone> known;
    const std::lock_guard guard(lock);
    auto found = known.find(id);
    if (found == known.end()) found = known.insert(id, QTimeZone(id));
    return *found;
}

QDateTime LocalTime(const WorldPlace& place, const QDateTime& utc) {
    const QTimeZone zone = CachedZone(place.zone);
    return zone.isValid() ? utc.toTimeZone(zone) : utc.toUTC();
}

QString OffsetText(int seconds) {
    const int minutes = std::abs(seconds) / 60;
    QString text = QStringLiteral("UTC%1%2").arg(seconds < 0 ? '-' : '+').arg(minutes / 60);
    if (minutes % 60 != 0) text += QStringLiteral(":%1").arg(minutes % 60, 2, 10, QLatin1Char('0'));
    return text;
}

QString DayOrNight(bool day) { return day ? QStringLiteral("Day") : QStringLiteral("Night"); }

}  // namespace

void PaintClockHands(QPainter& p, const QRectF& circle, const DialFace& face, bool seeThrough) {
    const QDateTime local = LocalTime({face.header, face.zone}, QDateTime::fromMSecsSinceEpoch(face.utcMs).toUTC());
    const QTime time = local.time();
    const double side = circle.width();
    const QPointF centre = circle.center();
    // Degrees clockwise from 12 o'clock.
    const auto at = [&](double degrees, double radius) {
        const double radians = degrees * std::numbers::pi / 180.0;
        return QPointF(centre.x() + std::sin(radians) * radius * side, centre.y() - std::cos(radians) * radius * side);
    };
    const auto text = [&](const QString& value, double y, double size, const QColor& color) {
        QFont font = p.font();
        font.setPixelSize(std::max(8, static_cast<int>(side * size)));
        p.setFont(font);
        p.setPen(color);
        const QRectF box(circle.left() + side * 0.2, circle.top() + side * (y - size), side * 0.6, side * size * 2.0);
        p.drawText(box, Qt::AlignCenter, QFontMetricsF(font).elidedText(value, Qt::ElideRight, box.width()));
    };

    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(kRim, side / 40.0));
    p.setBrush(seeThrough ? QBrush(Qt::NoBrush) : QBrush(Qt::black));
    p.drawEllipse(circle.adjusted(side / 80.0, side / 80.0, -side / 80.0, -side / 80.0));

    for (int i = 0; i < 60; ++i) {
        const bool hour = i % 5 == 0;
        p.setPen(QPen(hour ? QColor(Qt::white) : kMinute, hour ? 2 : 1));
        p.drawLine(at(i * 6.0, 0.46), at(i * 6.0, hour ? 0.41 : 0.435));
    }
    for (const auto& [degrees, figure] : {std::pair{0, "12"}, std::pair{90, "3"}, std::pair{180, "6"}, std::pair{270, "9"}}) {
        const QPointF spot = at(degrees, 0.35);
        QFont font = p.font();
        font.setPixelSize(std::max(8, static_cast<int>(side * 0.065)));
        p.setFont(font);
        p.setPen(kDim);
        p.drawText(QRectF(spot.x() - side * 0.08, spot.y() - side * 0.05, side * 0.16, side * 0.1), Qt::AlignCenter,
                   QString::fromLatin1(figure));
    }
    text(face.header, 0.29, 0.07, kAmber);
    text(time.toString(QStringLiteral("HH:mm")), 0.69, 0.085, Qt::white);
    text(QLocale().toString(local.date(), QStringLiteral("ddd d MMM")) + QStringLiteral(" · ") + DayOrNight(face.day ? *face.day : IsDayThere(face.zone, QDateTime::fromMSecsSinceEpoch(face.utcMs).toUTC())), 0.78, 0.05, kDim);

    const auto hand = [&](double degrees, double length, double width, const QColor& color, double tail = 0.0) {
        p.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(at(degrees + 180.0, tail), at(degrees, length));
    };
    hand((time.hour() % 12) * 30.0 + time.minute() * 0.5, 0.22, side / 33.0, Qt::white);
    hand(time.minute() * 6.0 + time.second() * 0.1, 0.33, side / 50.0, Qt::white);
    hand(time.second() * 6.0, 0.37, side / 130.0, kAmber, 0.07);
    p.setPen(Qt::NoPen);
    p.setBrush(kAmber);
    p.drawEllipse(centre, side * 0.025, side * 0.025);
    p.restore();
}

std::vector<ZoneChoice> ZoneChoices() {
    struct Found {
        QString country, city;
        QByteArray zone;
    };
    std::vector<Found> found;
    QMap<QString, int> zonesIn;
    for (const QByteArray& id : QTimeZone::availableTimeZoneIds()) {
        if (!id.contains('/') || id.startsWith("Etc/")) continue;
        const QString region = QString::fromLatin1(id).section('/', 0, 0);
        const QLocale::Territory territory = QTimeZone(id).territory();
        const QString country = territory == QLocale::AnyTerritory || territory == QLocale::World ? region : QLocale::territoryToString(territory);
        found.push_back({country, QString::fromLatin1(id).section('/', 1).replace('_', ' ').replace('/', QStringLiteral(", ")), id});
        ++zonesIn[country];
    }
    std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) {
        const int order = QString::localeAwareCompare(a.country, b.country);
        return order != 0 ? order < 0 : a.city < b.city;
    });
    std::vector<ZoneChoice> choices;
    for (const Found& f : found) {
        choices.push_back({f.country + QStringLiteral(": ") + f.city, zonesIn[f.country] == 1 ? f.country : f.city, f.zone});
    }
    return choices;
}

namespace {
QString& CtPlace() {
    static QString name;
    return name;
}
std::function<void(const QString&)>& CtPicker() {
    static std::function<void(const QString&)> picker;
    return picker;
}
}  // namespace

void SetCtPlacePicker(std::function<void(const QString&)> picker) { CtPicker() = std::move(picker); }

std::optional<std::pair<double, double>> ZonePosition(const QByteArray& zone) {
    static const QHash<QByteArray, std::pair<double, double>> known = {
        {"Africa/Abidjan", {5.3, -4.0}}, {"Africa/Accra", {5.6, -0.2}}, {"Africa/Addis_Ababa", {9.0, 38.7}},
        {"Africa/Algiers", {36.8, 3.0}}, {"Africa/Cairo", {30.0, 31.2}}, {"Africa/Casablanca", {33.6, -7.6}},
        {"Africa/Dakar", {14.7, -17.4}}, {"Africa/Dar_es_Salaam", {-6.8, 39.3}}, {"Africa/Harare", {-17.8, 31.0}},
        {"Africa/Johannesburg", {-26.2, 28.0}}, {"Africa/Kampala", {0.3, 32.6}}, {"Africa/Kinshasa", {-4.3, 15.3}},
        {"Africa/Lagos", {6.5, 3.4}}, {"Africa/Luanda", {-8.8, 13.2}}, {"Africa/Lusaka", {-15.4, 28.3}},
        {"Africa/Maputo", {-26.0, 32.6}}, {"Africa/Nairobi", {-1.3, 36.8}}, {"Africa/Tripoli", {32.9, 13.2}},
        {"Africa/Tunis", {36.8, 10.2}}, {"Africa/Windhoek", {-22.6, 17.1}}, {"America/Anchorage", {61.2, -149.9}},
        {"America/Argentina/Buenos_Aires", {-34.6, -58.4}}, {"America/Buenos_Aires", {-34.6, -58.4}}, {"America/Asuncion", {-25.3, -57.6}},
        {"America/Belize", {17.5, -88.2}}, {"America/Bogota", {4.7, -74.1}}, {"America/Caracas", {10.5, -66.9}},
        {"America/Chicago", {41.9, -87.6}}, {"America/Costa_Rica", {9.9, -84.1}}, {"America/Denver", {39.7, -105.0}},
        {"America/Detroit", {42.3, -83.0}}, {"America/Edmonton", {53.5, -113.5}}, {"America/El_Salvador", {13.7, -89.2}},
        {"America/Godthab", {64.2, -51.7}}, {"America/Nuuk", {64.2, -51.7}}, {"America/Guatemala", {14.6, -90.5}},
        {"America/Guayaquil", {-2.2, -79.9}}, {"America/Guyana", {6.8, -58.2}}, {"America/Halifax", {44.6, -63.6}},
        {"America/Havana", {23.1, -82.4}}, {"America/Jamaica", {18.0, -76.8}}, {"America/La_Paz", {-16.5, -68.1}},
        {"America/Lima", {-12.0, -77.0}}, {"America/Los_Angeles", {34.1, -118.2}}, {"America/Managua", {12.1, -86.3}},
        {"America/Manaus", {-3.1, -60.0}}, {"America/Mexico_City", {19.4, -99.1}}, {"America/Montevideo", {-34.9, -56.2}},
        {"America/New_York", {40.7, -74.0}}, {"America/Panama", {9.0, -79.5}}, {"America/Phoenix", {33.4, -112.1}},
        {"America/Port-au-Prince", {18.5, -72.3}}, {"America/Port_of_Spain", {10.7, -61.5}}, {"America/Puerto_Rico", {18.5, -66.1}},
        {"America/Regina", {50.4, -104.6}}, {"America/Santiago", {-33.4, -70.7}}, {"America/Santo_Domingo", {18.5, -69.9}},
        {"America/Sao_Paulo", {-23.5, -46.6}}, {"America/St_Johns", {47.6, -52.7}}, {"America/Tijuana", {32.5, -117.0}},
        {"America/Toronto", {43.7, -79.4}}, {"America/Vancouver", {49.3, -123.1}}, {"America/Winnipeg", {49.9, -97.1}},
        {"America/Barbados", {13.1, -59.6}}, {"America/Nassau", {25.1, -77.3}}, {"America/Cayman", {19.3, -81.4}},
        {"America/Curacao", {12.1, -68.9}}, {"America/Fortaleza", {-3.7, -38.5}}, {"Asia/Almaty", {43.3, 76.9}},
        {"Asia/Amman", {31.9, 35.9}}, {"Asia/Baghdad", {33.3, 44.4}}, {"Asia/Baku", {40.4, 49.9}},
        {"Asia/Bahrain", {26.2, 50.6}}, {"Asia/Bangkok", {13.8, 100.5}}, {"Asia/Beirut", {33.9, 35.5}},
        {"Asia/Calcutta", {22.6, 88.4}}, {"Asia/Kolkata", {22.6, 88.4}}, {"Asia/Colombo", {6.9, 79.9}},
        {"Asia/Damascus", {33.5, 36.3}}, {"Asia/Dhaka", {23.8, 90.4}}, {"Asia/Dubai", {25.2, 55.3}},
        {"Asia/Ho_Chi_Minh", {10.8, 106.7}}, {"Asia/Saigon", {10.8, 106.7}}, {"Asia/Hong_Kong", {22.3, 114.2}},
        {"Asia/Irkutsk", {52.3, 104.3}}, {"Asia/Jakarta", {-6.2, 106.8}}, {"Asia/Jerusalem", {31.8, 35.2}},
        {"Asia/Kabul", {34.5, 69.2}}, {"Asia/Karachi", {24.9, 67.0}}, {"Asia/Kathmandu", {27.7, 85.3}},
        {"Asia/Katmandu", {27.7, 85.3}}, {"Asia/Krasnoyarsk", {56.0, 92.9}}, {"Asia/Kuala_Lumpur", {3.1, 101.7}},
        {"Asia/Kuwait", {29.4, 48.0}}, {"Asia/Macau", {22.2, 113.5}}, {"Asia/Manila", {14.6, 121.0}},
        {"Asia/Muscat", {23.6, 58.4}}, {"Asia/Nicosia", {35.2, 33.4}}, {"Asia/Novosibirsk", {55.0, 82.9}},
        {"Asia/Qatar", {25.3, 51.5}}, {"Asia/Rangoon", {16.8, 96.2}}, {"Asia/Yangon", {16.8, 96.2}},
        {"Asia/Riyadh", {24.7, 46.7}}, {"Asia/Seoul", {37.6, 127.0}}, {"Asia/Shanghai", {31.2, 121.5}},
        {"Asia/Singapore", {1.3, 103.8}}, {"Asia/Taipei", {25.0, 121.6}}, {"Asia/Tashkent", {41.3, 69.3}},
        {"Asia/Tbilisi", {41.7, 44.8}}, {"Asia/Tehran", {35.7, 51.4}}, {"Asia/Tokyo", {35.7, 139.7}},
        {"Asia/Ulaanbaatar", {47.9, 106.9}}, {"Asia/Vladivostok", {43.1, 131.9}}, {"Asia/Yakutsk", {62.0, 129.7}},
        {"Asia/Yekaterinburg", {56.8, 60.6}}, {"Asia/Yerevan", {40.2, 44.5}}, {"Atlantic/Azores", {37.7, -25.7}},
        {"Atlantic/Bermuda", {32.3, -64.8}}, {"Atlantic/Canary", {28.1, -15.4}}, {"Atlantic/Cape_Verde", {14.9, -23.5}},
        {"Atlantic/Faroe", {62.0, -6.8}}, {"Atlantic/Madeira", {32.7, -16.9}}, {"Atlantic/Reykjavik", {64.1, -21.9}},
        {"Atlantic/Stanley", {-51.7, -57.9}}, {"Australia/Adelaide", {-34.9, 138.6}}, {"Australia/Brisbane", {-27.5, 153.0}},
        {"Australia/Darwin", {-12.5, 130.8}}, {"Australia/Hobart", {-42.9, 147.3}}, {"Australia/Melbourne", {-37.8, 145.0}},
        {"Australia/Perth", {-32.0, 115.9}}, {"Australia/Sydney", {-33.9, 151.2}}, {"Europe/Amsterdam", {52.4, 4.9}},
        {"Europe/Andorra", {42.5, 1.5}}, {"Europe/Athens", {38.0, 23.7}}, {"Europe/Belgrade", {44.8, 20.5}},
        {"Europe/Berlin", {52.5, 13.4}}, {"Europe/Bratislava", {48.1, 17.1}}, {"Europe/Brussels", {50.8, 4.4}},
        {"Europe/Bucharest", {44.4, 26.1}}, {"Europe/Budapest", {47.5, 19.0}}, {"Europe/Chisinau", {47.0, 28.9}},
        {"Europe/Copenhagen", {55.7, 12.6}}, {"Europe/Dublin", {53.3, -6.3}}, {"Europe/Gibraltar", {36.1, -5.4}},
        {"Europe/Guernsey", {49.5, -2.5}}, {"Europe/Helsinki", {60.2, 24.9}}, {"Europe/Isle_of_Man", {54.2, -4.5}},
        {"Europe/Istanbul", {41.0, 29.0}}, {"Europe/Jersey", {49.2, -2.1}}, {"Europe/Kaliningrad", {54.7, 20.5}},
        {"Europe/Kiev", {50.5, 30.5}}, {"Europe/Kyiv", {50.5, 30.5}}, {"Europe/Lisbon", {38.7, -9.1}},
        {"Europe/Ljubljana", {46.1, 14.5}}, {"Europe/London", {51.5, -0.1}}, {"Europe/Luxembourg", {49.6, 6.1}},
        {"Europe/Madrid", {40.4, -3.7}}, {"Europe/Malta", {35.9, 14.5}}, {"Europe/Minsk", {53.9, 27.6}},
        {"Europe/Monaco", {43.7, 7.4}}, {"Europe/Moscow", {55.8, 37.6}}, {"Europe/Oslo", {59.9, 10.7}},
        {"Europe/Paris", {48.9, 2.4}}, {"Europe/Prague", {50.1, 14.4}}, {"Europe/Riga", {56.9, 24.1}},
        {"Europe/Rome", {41.9, 12.5}}, {"Europe/Samara", {53.2, 50.2}}, {"Europe/Sarajevo", {43.9, 18.4}},
        {"Europe/Skopje", {42.0, 21.4}}, {"Europe/Sofia", {42.7, 23.3}}, {"Europe/Stockholm", {59.3, 18.1}},
        {"Europe/Tallinn", {59.4, 24.8}}, {"Europe/Tirane", {41.3, 19.8}}, {"Europe/Vienna", {48.2, 16.4}},
        {"Europe/Vilnius", {54.7, 25.3}}, {"Europe/Warsaw", {52.2, 21.0}}, {"Europe/Zagreb", {45.8, 16.0}},
        {"Europe/Zurich", {47.4, 8.5}}, {"Indian/Maldives", {4.2, 73.5}}, {"Indian/Mauritius", {-20.2, 57.5}},
        {"Indian/Reunion", {-20.9, 55.5}}, {"Indian/Mahe", {-4.6, 55.5}}, {"Pacific/Auckland", {-36.8, 174.8}},
        {"Pacific/Chatham", {-44.0, -176.6}}, {"Pacific/Fiji", {-18.1, 178.4}}, {"Pacific/Guam", {13.5, 144.8}},
        {"Pacific/Honolulu", {21.3, -157.9}}, {"Pacific/Noumea", {-22.3, 166.5}}, {"Pacific/Port_Moresby", {-9.4, 147.2}},
        {"Pacific/Tahiti", {-17.5, -149.6}}, {"Pacific/Tongatapu", {-21.1, -175.2}}, {"Pacific/Apia", {-13.8, -171.8}},
    };
    const auto found = known.constFind(zone);
    return found == known.constEnd() ? std::nullopt : std::optional(*found);
}

bool IsDayThere(const QByteArray& zone, const QDateTime& utc) {
    if (const auto at = ZonePosition(zone)) {
        const auto sun = hl2::logbook::SolarSubpoint(static_cast<double>(utc.toSecsSinceEpoch()));
        return hl2::logbook::IsDaylight(at->first, at->second, sun.lat, sun.lon);
    }
    const int hour = utc.toTimeZone(CachedZone(zone)).time().hour();
    return hour >= 6 && hour < 18;
}

void SetCtWorldPlace(const QString& name) { CtPlace() = name; }

int CtWorldPlaceIn(const std::vector<WorldPlace>& places) {
    for (size_t i = 0; i < places.size(); ++i) {
        QString sent = places[i].name;   // these characters separate the fields of the CT's command, so arrive as spaces
        sent.replace(';', ' ').replace(',', ' ').replace(':', ' ');
        if (sent == CtPlace()) return static_cast<int>(i);
    }
    return -1;
}

std::vector<WorldPlace> LoadWorldPlaces() {
    std::vector<WorldPlace> places;
    for (const QString& line : QSettings().value(kPlacesKey).toStringList()) {
        const QString name = line.section('|', 0, 0);
        const QByteArray zone = line.section('|', 1, 1).toLatin1();
        if (!name.isEmpty() && CachedZone(zone).isValid()) places.push_back({name, zone});
    }
    return places.empty() ? StartingPlaces() : places;
}

void SaveWorldPlaces(const std::vector<WorldPlace>& places) {
    QStringList lines;
    for (const WorldPlace& place : places) lines << place.name + '|' + QString::fromLatin1(place.zone);
    QSettings().setValue(kPlacesKey, lines);
}

DialFace WorldClockFace(const WorldPlace& place, const QDateTime& utc) {
    const QDateTime local = LocalTime(place, utc);
    const bool day = IsDayThere(place.zone, utc);
    DialFace face;
    face.header = place.name;
    face.main = local.time().toString(QStringLiteral("HH:mm"));
    face.middle = QLocale().toString(local.date(), QStringLiteral("ddd d MMM"));
    face.footer = OffsetText(local.offsetFromUtc()) + QStringLiteral(" · ") + DayOrNight(day);
    face.day = day;
    face.ring = local.time().second() / 59.0;
    face.zone = place.zone;
    face.utcMs = utc.toMSecsSinceEpoch();
    return face;
}

void PaintWorldClock(QPainter& painter, const QRectF& circle, const WorldPlace& place, const QDateTime& utc, DialLook look,
                     bool seeThrough) {
    PaintDialFace(painter, circle, WorldClockFace(place, utc), seeThrough, look);
}

WorldClockWidget::WorldClockWidget(QWidget* parent) : QWidget(parent), _places(LoadWorldPlaces()) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    SetLookKey(QStringLiteral("worldClock/look"));
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] {
        if (!isVisible()) return;
        // Looked at twice a second so as not to miss a second, drawn when the second has changed. The settings (the registry,
        // on Windows) are only asked every two seconds: another clock changing the list or the look can wait that long.
        const qint64 second = QDateTime::currentSecsSinceEpoch();
        const bool askSettings = ++_settingsTicks >= 4;
        if (!askSettings) {
            if (second == _second) return;
            _second = second;
            NoticeShape();   // a station logged meanwhile adds a clock: the HUD is told as before, once a second
            update();
            return;
        }
        _settingsTicks = 0;
        const bool list = QSettings().value(_lookKey + "List", false).toBool();
        const std::vector<WorldPlace> places = LoadWorldPlaces();
        const int look = QSettings().value(_lookKey, static_cast<int>(DialLook::Needle)).toInt();
        const int layout = QSettings().value(_lookKey + (list ? "ListLayout" : "Layout"), 0).toInt();
        if (second == _second && places == _places && look == static_cast<int>(_look) && layout == LayoutChoice() && list == _list) return;
        _second = second;
        _places = places;
        SetLookKey(_lookKey);
    });
    timer->start(500);
    // A station picked from a spot: drawn smoothly while its clock is lit, and once more to clear it.
    auto* flashTimer = new QTimer(this);
    connect(flashTimer, &QTimer::timeout, this, [this] {
        const bool lit = ContactFlash(QDateTime::currentMSecsSinceEpoch()) > 0.0;
        if (isVisible() && (lit || _flashing)) {
            NoticeShape();   // the first pick adds a clock
            update();
        }
        _flashing = lit;
    });
    flashTimer->start(50);
    _made = true;
}

QColor WorldClockWidget::FlashColour() const {
    const QString preset = window()->property("HudAccentPreset").toString();
    return preset.isEmpty() ? AccentColorFor(this) : AccentColor(preset);
}

void WorldClockWidget::SetLookKey(const QString& key) {
    _lookKey = key;
    const bool wasList = _list;
    const int stored = QSettings().value(key, static_cast<int>(DialLook::Needle)).toInt();
    _look = static_cast<DialLook>(std::clamp(stored, 0, kDialLookCount - 1));
    _layoutChoice = std::clamp(QSettings().value(key + "Layout", 0).toInt(), -8, 8);
    _list = QSettings().value(key + "List", false).toBool();
    _listLayout = std::clamp(QSettings().value(key + "ListLayout", 0).toInt(), -8, 8);
    ApplyMinimumSize();
    if (_made && wasList != _list) ResizeForView();   // switched from the HUD's menu, which shares the choice
    NoticeShape();
    update();
}

void WorldClockWidget::SetLayoutChoice(int choice) {
    (_list ? _listLayout : _layoutChoice) = std::clamp(choice, -8, 8);
    QSettings().setValue(_lookKey + (_list ? "ListLayout" : "Layout"), LayoutChoice());
    if (_list && isWindow()) FitWindowToList();
    NoticeShape();
    update();
}

int WorldClockWidget::Count() const {
    return static_cast<int>(_places.size()) + (LastContactTime(QDateTime::currentDateTimeUtc()) ? 1 : 0);
}

void WorldClockWidget::NoticeShape() {
    const std::pair<int, int> shape{_list ? 100 + _listLayout : _layoutChoice, Count()};   // 100 up: the list
    if (shape == _shape) return;
    _shape = shape;
    if (_made && _list && isWindow()) FitWindowToList();   // a place added or removed, or a station logged
    if (layoutChanged) layoutChanged();
}

std::pair<int, int> WorldClockWidget::Grid(int count, int widthPx, int heightPx) const {
    if (count <= 0) return {1, 1};
    if (const int choice = LayoutChoice(); choice != 0) {
        const int asked = std::min(std::abs(choice), count);
        const int other = (count + asked - 1) / asked;
        return choice > 0 ? std::pair{asked, other} : std::pair{other, asked};
    }
    if (_list) return {1, count};   // automatic: one under another
    int columns = 1;
    double cell = 0.0;
    for (int c = 1; c <= count; ++c) {
        const int rows = (count + c - 1) / c;
        const double fit = std::min(widthPx / static_cast<double>(c), heightPx / static_cast<double>(rows));
        if (fit > cell) {
            cell = fit;
            columns = c;
        }
    }
    return {columns, (count + columns - 1) / columns};
}

void WorldClockWidget::ApplyMinimumSize() {
    if (!isWindow()) return;   // on a HUD the size is the HUD's to set
    setMinimumSize(_list ? QSize(230, 60) : QSize(200, 140));
}

void WorldClockWidget::SetList(bool on) {
    if (on == _list) return;
    _list = on;
    QSettings().setValue(_lookKey + "List", on);
    ApplyMinimumSize();
    ResizeForView();
    NoticeShape();
    update();
}

void WorldClockWidget::ResizeForView() {
    if (!isWindow()) return;
    if (_list) {
        // The round clocks' size is kept to go back to (not a size that is already a list's).
        if (height() > Count() * kRowHeight + 40) QSettings().setValue(_lookKey + "FaceSize", size());
        FitWindowToList();
    } else {
        resize(QSettings().value(_lookKey + "FaceSize", QSize(720, 480)).toSize());
    }
}

void WorldClockWidget::FitWindowToList() {
    const auto [columns, rows] = Grid(Count(), width(), height());
    QSize wanted(columns * kColumnWidth + 12, rows * kRowHeight + 8);
    if (const QScreen* on = screen()) wanted = wanted.boundedTo(on->availableGeometry().size());   // many columns still fit
    resize(wanted);
}

int WorldClockWidget::HeightFor(int widthPx, int mostPx) const {
    if (_list) return std::clamp(Grid(Count(), widthPx, mostPx).second * kRowHeight + 8, 40, std::max(40, mostPx));
    if (_layoutChoice == 0 || widthPx <= 0) return mostPx;
    const auto [columns, rows] = Grid(Count(), widthPx, mostPx);
    const double cell = std::min(widthPx / static_cast<double>(columns), mostPx / static_cast<double>(rows));
    return std::max(40, static_cast<int>(std::ceil(cell * rows)));
}

void WorldClockWidget::SetSeeThrough(bool on) {
    _seeThrough = on;
    update();
}

void WorldClockWidget::Store(std::vector<WorldPlace> places) {
    _places = std::move(places);
    SaveWorldPlaces(_places);
    update();
}

// Name, time, day and date, offset. The dot is amber by day and blue by night.
void WorldClockWidget::PaintList(QPainter& painter, const QDateTime& utc) {
    const std::optional<ContactTime> contact = LastContactTime(utc);
    const int places = static_cast<int>(_places.size());
    const int count = places + (contact ? 1 : 0);
    _dials.clear();
    if (count == 0) return;
    const auto [columns, rows] = Grid(count, width(), height());
    const double cell = std::min((width() - 12.0) / columns, 460.0);
    const double wide = columns > 1 ? cell - 10.0 : cell;
    const double row = std::min({static_cast<double>(kRowHeight), (height() - 8.0) / rows, wide / 10.0});   // narrow columns: smaller text
    const int onCt = CtWorldPlaceIn(_places);
    painter.setRenderHint(QPainter::Antialiasing);
    for (int i = 0; i < count; ++i) {
        const QRectF line(6.0 + (i / rows) * cell, 4.0 + (i % rows) * row, wide, row);   // read down, then across
        const bool isContact = i >= places;
        const WorldPlace place = isContact ? WorldPlace{ContactClockName(*contact), contact->zone} : _places[static_cast<size_t>(i)];
        _dials.push_back(line);
        const double flash = isContact ? ContactFlash(QDateTime::currentMSecsSinceEpoch()) : 0.0;
        if (i == onCt) painter.fillRect(line, QColor(255, 176, 0, 50));
        else if ((i % rows) % 2 == 1) painter.fillRect(line, QColor(255, 255, 255, 12));

        QString time = QStringLiteral("--:--"), date, offset = QStringLiteral("zone unknown");
        if (!place.zone.isEmpty()) {
            const QDateTime local = LocalTime(place, utc);
            time = local.time().toString(QStringLiteral("HH:mm"));
            date = QLocale().toString(local.date(), QStringLiteral("ddd d"));
            offset = OffsetText(local.offsetFromUtc());
            painter.setPen(Qt::NoPen);
            painter.setBrush(IsDayThere(place.zone, utc) ? kAmber : QColor(80, 130, 220));
            painter.drawEllipse(QPointF(line.left() + row * 0.3, line.center().y()), row * 0.15, row * 0.15);
        }
        const auto column = [&](double from, double to, int align, const QString& text, const QColor& colour, double size, bool mono) {
            QFont font = painter.font();
            font.setFamily(mono ? QStringLiteral("Consolas") : this->font().family());
            font.setPixelSize(std::max(8, static_cast<int>(row * size)));
            font.setBold(mono);
            painter.setFont(font);
            QColor shade = colour;
            if (flash > 0.0) {   // to the accent colour and back, as a spot list does
                const QColor accent = FlashColour();
                shade = QColor::fromRgbF(colour.redF() + (accent.redF() - colour.redF()) * flash,
                                         colour.greenF() + (accent.greenF() - colour.greenF()) * flash,
                                         colour.blueF() + (accent.blueF() - colour.blueF()) * flash);
            }
            painter.setPen(shade);
            const QRectF box(line.left() + wide * from, line.top(), wide * (to - from), row);
            painter.drawText(box, align | Qt::AlignVCenter, QFontMetricsF(font).elidedText(text, Qt::ElideRight, box.width()));
        };
        column(0.08, 0.44, Qt::AlignLeft, place.name, kAmber, 0.54, false);
        column(0.44, 0.62, Qt::AlignRight, time, Qt::white, 0.74, true);
        column(0.65, 0.78, Qt::AlignLeft, date, kDim, 0.50, false);
        column(0.78, 1.0, Qt::AlignRight, offset, kDim, 0.46, false);
    }
}

void WorldClockWidget::paintEvent(QPaintEvent*) {
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (_list) {
        QPainter painter(this);
        if (isWindow()) painter.fillRect(rect(), QColor(16, 16, 20));
        PaintList(painter, now);
        return;
    }
    const std::optional<ContactTime> contact = LastContactTime(now);
    const int places = static_cast<int>(_places.size());
    const int count = places + (contact ? 1 : 0);
    if (count == 0) return;
    const auto [columns, rows] = Grid(count, width(), height());
    const double cell = std::min(width() / static_cast<double>(columns), height() / static_cast<double>(rows));
    const double left = (width() - columns * cell) / 2.0, top = (height() - rows * cell) / 2.0;
    const double gap = cell * 0.06;   // round each clock

    QPainter painter(this);
    if (isWindow()) painter.fillRect(rect(), QColor(16, 16, 20));   // on a HUD the background stays see-through
    _dials.clear();
    const int onCt = CtWorldPlaceIn(_places);
    for (int i = 0; i < count; ++i) {
        const QRectF spot(left + (i % columns) * cell + gap, top + (i / columns) * cell + gap, cell - 2 * gap, cell - 2 * gap);
        if (i < places) {
            PaintWorldClock(painter, spot, _places[static_cast<size_t>(i)], now, _look, _seeThrough);
        } else if (!contact->zone.isEmpty()) {
            PaintWorldClock(painter, spot, {ContactClockName(*contact), contact->zone}, now, _look, _seeThrough);
        } else {   // a country with several time zones and no locator: say so rather than guess
            DialFace face;
            face.header = contact->call;
            face.main = QStringLiteral("--:--");
            face.middle = contact->country;
            face.footer = QStringLiteral("zone unknown");
            PaintDialFace(painter, spot, face, _seeThrough, _look);
        }
        if (i == onCt) {   // the one on the Loupedeck CT now
            painter.save();
            painter.setPen(QPen(QColor(255, 176, 0), std::max(2.0, spot.width() / 40.0)));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(spot);
            painter.restore();
        }
        if (const double flash = i >= places ? ContactFlash(QDateTime::currentMSecsSinceEpoch()) : 0.0; flash > 0.0) {
            QColor ring = FlashColour(), glow = ring;
            ring.setAlphaF(static_cast<float>(flash));
            glow.setAlphaF(static_cast<float>(flash * 0.4));
            painter.save();
            painter.setPen(QPen(ring, std::max(3.0, spot.width() / 25.0)));
            painter.setBrush(glow);
            painter.drawEllipse(spot);
            painter.restore();
        }
        PaintLookSpot(painter, spot);
        _dials.push_back(spot);
    }
}

void WorldClockWidget::UseLook(DialLook look) {
    _look = look;
    QSettings().setValue(_lookKey, static_cast<int>(look));
    update();
}

void WorldClockWidget::mousePressEvent(QMouseEvent* event) {
    const bool onSpot = !_list && event->button() == Qt::LeftButton && std::any_of(_dials.begin(), _dials.end(), [event](const QRectF& dial) {
                            return LookSpotIn(dial).contains(event->position());
                        });
    if ((!_list && event->button() == Qt::MiddleButton) || onSpot) {
        UseLook(static_cast<DialLook>((static_cast<int>(_look) + 1) % kDialLookCount));
        return;
    }
    // While the CT shows its world clock, a tap on one of the places here puts that place on it. Otherwise the press goes on up.
    if (event->button() == Qt::LeftButton && !CtPlace().isEmpty() && CtPicker()) {
        for (size_t i = 0; i < _dials.size() && i < _places.size(); ++i) {
            // Only the middle of a clock: the rest is left for dragging a HUD about.
            const QPointF from = event->position() - _dials[i].center();
            if (_list ? !_dials[i].contains(event->position()) : std::hypot(from.x(), from.y()) > _dials[i].width() / 4.0) continue;
            CtPicker()(_places[i].name);
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void WorldClockWidget::contextMenuEvent(QContextMenuEvent* event) {
    QMenu menu(this);
    FillMenu(menu);
    menu.exec(event->globalPos());
}

void WorldClockWidget::FillMenu(QMenu& menu) {
    QAction* digital = menu.addAction(QStringLiteral("Digital list"));
    digital->setCheckable(true);
    digital->setChecked(_list);
    connect(digital, &QAction::triggered, this, &WorldClockWidget::SetList);
    QMenu* looks = menu.addMenu(QStringLiteral("Dial look"));
    auto* group = new QActionGroup(looks);
    for (int i = 0; i < kDialLookCount; ++i) {
        const auto look = static_cast<DialLook>(i);
        QAction* action = looks->addAction(QString::fromLatin1(DialLookName(look)));
        action->setCheckable(true);
        action->setChecked(look == _look);
        group->addAction(action);
        connect(action, &QAction::triggered, this, [this, look] { UseLook(look); });
    }

    QMenu* layouts = menu.addMenu(QStringLiteral("Layout"));
    looks->setEnabled(!_list);   // for the round clocks
    auto* layoutGroup = new QActionGroup(layouts);
    const auto offer = [this, layouts, layoutGroup](const QString& text, int choice) {
        QAction* action = layouts->addAction(text);
        action->setCheckable(true);
        action->setChecked(choice == LayoutChoice());
        layoutGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, choice] { SetLayoutChoice(choice); });
    };
    offer(QStringLiteral("Automatic"), 0);
    layouts->addSeparator();
    for (int rows = 1; rows <= (_list ? 8 : 3); ++rows) offer(QString::number(rows) + (rows == 1 ? " row" : " rows"), -rows);
    layouts->addSeparator();
    for (int columns = 1; columns <= 4; ++columns) offer(QString::number(columns) + (columns == 1 ? " column" : " columns"), columns);

    connect(menu.addAction(QStringLiteral("Add a place...")), &QAction::triggered, this, [this] {
        const std::vector<ZoneChoice> choices = ZoneChoices();
        QStringList labels;
        for (const ZoneChoice& choice : choices) labels << choice.label;
        // No parent: a HUD's see-through style sheet would make the box unreadable. The HUD may be rebuilt while it is open.
        const QPointer<QWidget> self(this);
        const auto prepare = [](QInputDialog& dialog, const QString& label) {
            dialog.setStyleSheet(PanelStyleSheet());
            dialog.setWindowFlag(Qt::WindowStaysOnTopHint);   // above the HUDs
            dialog.setWindowTitle(QStringLiteral("Add a place"));
            dialog.setLabelText(label);
        };
        QInputDialog pick;
        prepare(pick, QStringLiteral("Country and city"));
        pick.setComboBoxItems(labels);
        if (pick.exec() != QDialog::Accepted || !self) return;
        const auto at = labels.indexOf(pick.textValue());
        if (at < 0) return;
        const ZoneChoice& chosen = choices[static_cast<size_t>(at)];
        QInputDialog naming;
        prepare(naming, QStringLiteral("Name on the clock"));
        naming.setTextValue(chosen.suggested);
        if (naming.exec() != QDialog::Accepted || !self) return;
        const QString name = naming.textValue().remove('|').trimmed();
        if (name.isEmpty()) return;
        auto places = _places;
        places.push_back({name, chosen.zone});
        Store(std::move(places));
    });
    QMenu* earlier = menu.addMenu(QStringLiteral("Move a place earlier"));
    QMenu* remove = menu.addMenu(QStringLiteral("Remove a place"));
    remove->setEnabled(_places.size() > 1);
    earlier->setEnabled(_places.size() > 1);
    for (size_t i = 0; i < _places.size(); ++i) {
        connect(remove->addAction(_places[i].name), &QAction::triggered, this, [this, i] {
            auto places = _places;
            if (i >= places.size()) return;
            places.erase(places.begin() + static_cast<std::ptrdiff_t>(i));
            Store(std::move(places));
        });
        if (i == 0) continue;
        connect(earlier->addAction(_places[i].name), &QAction::triggered, this, [this, i] {
            auto places = _places;
            if (i >= places.size()) return;
            std::swap(places[i - 1], places[i]);
            Store(std::move(places));
        });
    }

    if (extraMenu) extraMenu(menu);
}

} // namespace hl2::gui
