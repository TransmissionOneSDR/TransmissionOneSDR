#include "band_conditions.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTime>
#include <QXmlStreamReader>

#include "hl2/logbook/geo_math.hpp"

namespace hl2::gui {

SolarData ParseSolarXml(const QByteArray& xml) {
    SolarData data;
    QXmlStreamReader reader(xml);
    bool inConditions = false, inVhf = false;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement()) {
            const QString name = reader.name().toString();
            if (name == "calculatedconditions") { inConditions = true; continue; }
            if (name == "calculatedvhfconditions") { inVhf = true; continue; }
            if (name == "band" && inConditions) {
                BandCondition band;
                band.band = reader.attributes().value("name").toString();
                band.night = reader.attributes().value("time").toString().compare("night", Qt::CaseInsensitive) == 0;
                band.condition = reader.readElementText().trimmed();
                if (!band.band.isEmpty()) data.bands.push_back(band);
                continue;
            }
            if (name == "phenomenon" && inVhf) {
                VhfCondition vhf;
                vhf.phenomenon = reader.attributes().value("name").toString();
                vhf.location = reader.attributes().value("location").toString();
                vhf.status = reader.readElementText().trimmed();
                data.vhf.push_back(vhf);
                continue;
            }
            if (name == "source") { data.source = reader.readElementText().trimmed(); continue; }
            if (name == "updated") data.updated = reader.readElementText().trimmed();
            else if (name == "solarflux") data.solarFlux = reader.readElementText().trimmed();
            else if (name == "aindex") data.aIndex = reader.readElementText().trimmed();
            else if (name == "kindex") data.kIndex = reader.readElementText().trimmed();
            else if (name == "sunspots") data.sunspots = reader.readElementText().trimmed();
            else if (name == "xray") data.xray = reader.readElementText().trimmed();
            else if (name == "solarwind") data.solarWind = reader.readElementText().trimmed();
            else if (name == "magneticfield") data.magneticField = reader.readElementText().trimmed();
            else if (name == "geomagfield") data.geomagField = reader.readElementText().trimmed();
            else if (name == "signalnoise") data.signalNoise = reader.readElementText().trimmed();
        } else if (reader.isEndElement()) {
            const QString name = reader.name().toString();
            if (name == "calculatedconditions") inConditions = false;
            if (name == "calculatedvhfconditions") inVhf = false;
        }
    }
    data.valid = !reader.hasError() && !data.bands.isEmpty();
    return data;
}

int ConditionRank(const QString& condition) {
    const QString c = condition.trimmed();
    if (c.compare("Good", Qt::CaseInsensitive) == 0) return 3;
    if (c.compare("Fair", Qt::CaseInsensitive) == 0) return 2;
    if (c.compare("Poor", Qt::CaseInsensitive) == 0) return 1;
    return 0;
}

QStringList BestBands(const SolarData& data, bool night) {
    int best = 0;
    for (const auto& band : data.bands) {
        if (band.night == night) best = qMax(best, ConditionRank(band.condition));
    }
    QStringList result;
    if (best < 2) return result; // "Poor" everywhere is not worth recommending
    for (const auto& band : data.bands) {
        if (band.night == night && ConditionRank(band.condition) == best) result << band.band;
    }
    return result;
}

QString KIndexMeaning(const QString& kIndex) {
    bool ok = false;
    const int k = kIndex.trimmed().toInt(&ok);
    if (!ok) return {};
    if (k <= 1) return "quiet";
    if (k == 2) return "fairly quiet";
    if (k == 3) return "unsettled";
    if (k == 4) return "active";
    return "stormy";
}

QString BandAdvice(const SolarData& data, bool night) {
    if (!data.valid) return "No band-condition data yet.";
    QString text;
    const QStringList best = BestBands(data, night);
    const QString period = night ? "at night" : "in daylight";
    if (best.isEmpty()) {
        text = QString("Conditions are poor on every group %1. Try again later, or look at the lower bands and any local nets.").arg(period);
    } else {
        int rank = 0;
        for (const auto& band : data.bands) {
            if (band.night == night && band.band == best.first()) rank = ConditionRank(band.condition);
        }
        text = QString("Best bets %1: %2 (%3).").arg(period, best.join(" and "), rank >= 3 ? "good" : "fair");
    }
    bool ok = false;
    const int k = data.kIndex.trimmed().toInt(&ok);
    if (ok && k >= 5) text += " The magnetic field is stormy (K " + QString::number(k) + "), so expect fading and dropouts on HF.";
    else if (ok && k == 4) text += " The magnetic field is active (K 4): signals may fade.";
    return text;
}

QString BandConditionsToScript(const SolarData& data, bool night, const QString& accent, const QString& accentLight) {
    QJsonObject o;
    o["valid"] = data.valid;
    o["night"] = night;
    o["accent"] = accent;
    o["accentLight"] = accentLight;
    if (data.valid) {
        o["advice"] = BandAdvice(data, night);
        QJsonArray bands;
        for (const QString& group : {QString("80m-40m"), QString("30m-20m"), QString("17m-15m"), QString("12m-10m")}) {
            QString day = "?", nightCondition = "?";
            for (const auto& band : data.bands) {
                if (band.band != group) continue;
                (band.night ? nightCondition : day) = band.condition;
            }
            QJsonObject b;
            b["band"] = group;
            b["day"] = day;
            b["night"] = nightCondition;
            bands.append(b);
        }
        o["bands"] = bands;
        QJsonObject solar;
        solar["flux"] = data.solarFlux;
        solar["sunspots"] = data.sunspots;
        solar["a"] = data.aIndex;
        solar["k"] = data.kIndex;
        solar["kMeaning"] = KIndexMeaning(data.kIndex);
        solar["geomag"] = data.geomagField.toLower();
        solar["noise"] = data.signalNoise;
        solar["updated"] = data.updated;
        o["solar"] = solar;
        QStringList vhf;
        for (const auto& v : data.vhf) {
            if (!v.status.isEmpty() && v.status.compare("Band Closed", Qt::CaseInsensitive) != 0) vhf << QString("%1 (%2): %3").arg(v.phenomenon, v.location, v.status);
        }
        o["vhf"] = vhf.join("; ");
    }
    return "renderBandConditions(" + QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)) + ")";
}

SolarData LoadCachedSolarData(QDateTime* fetchedAt) {
    QSettings settings;
    if (fetchedAt) *fetchedAt = QDateTime::fromSecsSinceEpoch(settings.value("bandConditions/fetchedAt", 0).toLongLong());
    return ParseSolarXml(settings.value("bandConditions/xml").toByteArray());
}

bool IsNightAtHome() {
    QSettings settings;
    if (settings.contains("stats/homeLat") && settings.contains("stats/homeLon")) {
        const auto sun = hl2::logbook::SolarSubpoint(static_cast<double>(QDateTime::currentDateTimeUtc().toSecsSinceEpoch()));
        return !hl2::logbook::IsDaylight(settings.value("stats/homeLat").toDouble(), settings.value("stats/homeLon").toDouble(), sun.lat, sun.lon);
    }
    const int hour = QTime::currentTime().hour();
    return hour < 7 || hour >= 19;
}

} // namespace hl2::gui
