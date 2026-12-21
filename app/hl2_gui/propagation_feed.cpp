#include "propagation_feed.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QTimeZone>

#include <cmath>

namespace hl2::gui {

namespace {

// A number that the feed may give as a JSON number or as text ("30.4"); false when absent, null or not a number.
bool NumberOf(const QJsonValue& value, double& out) {
    if (value.isDouble()) { out = value.toDouble(); return std::isfinite(out); }
    if (value.isString()) {
        bool ok = false;
        const double v = value.toString().trimmed().toDouble(&ok);
        if (ok && std::isfinite(v)) { out = v; return true; }
    }
    return false;
}

} // namespace

QVector<PropStation> ParsePropagationJson(const QByteArray& json, const QDateTime& nowUtc, int maxAgeMinutes) {
    QVector<PropStation> stations;
    const QJsonDocument document = QJsonDocument::fromJson(json);
    const QJsonArray entries = document.isArray() ? document.array()
                               : document.isObject() ? document.object().value("stations").toArray() : QJsonArray();
    for (const QJsonValue& entryValue : entries) {
        const QJsonObject entry = entryValue.toObject();
        // The station is a nested object in the real feed; tolerate the flat form too.
        const QJsonObject station = entry.value("station").isObject() ? entry.value("station").toObject() : entry;

        PropStation s;
        if (!NumberOf(entry.value("mufd"), s.mufd)) continue;
        if (!(NumberOf(station.value("latitude"), s.lat) || NumberOf(station.value("lat"), s.lat))) continue;
        if (!(NumberOf(station.value("longitude"), s.lon) || NumberOf(station.value("lon"), s.lon))) continue;
        if (s.lat < -90.0 || s.lat > 90.0) continue;
        if (s.lon > 180.0) s.lon -= 360.0;            // the feed uses 0..360
        if (s.lon < -180.0 || s.lon > 180.0) continue;
        s.lat = std::round(s.lat * 10000.0) / 10000.0;   // 353.3 - 360 must read -6.7, not -6.699999999999989
        s.lon = std::round(s.lon * 10000.0) / 10000.0;

        s.code = station.value("code").toString();
        s.name = station.value("name").toString();
        s.hasFof2 = NumberOf(entry.value("fof2"), s.fof2);

        s.time = QDateTime::fromString(entry.value("time").toString(), Qt::ISODate);
        s.time.setTimeZone(QTimeZone::UTC);                    // the feed gives UTC without a zone marker
        if (!s.time.isValid()) continue;
        if (s.time.secsTo(nowUtc) > static_cast<qint64>(maxAgeMinutes) * 60) continue;
        stations.push_back(s);
    }
    return stations;
}

QString PropagationToScript(const QVector<PropStation>& stations, qint64 fetchedAtMs) {
    QJsonArray array;
    for (const PropStation& s : stations) {
        QJsonObject o;
        o["code"] = s.code;
        o["name"] = s.name;
        o["lat"] = s.lat;
        o["lon"] = s.lon;
        o["mufd"] = s.mufd;
        if (s.hasFof2) o["fof2"] = s.fof2;
        array.append(o);
    }
    QJsonObject payload;
    payload["stations"] = array;
    payload["fetchedAt"] = static_cast<double>(fetchedAtMs);
    return "renderPropMap(" + QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)) + ")";
}

} // namespace hl2::gui
