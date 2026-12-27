#include "log_upload.hpp"

#include <QStandardPaths>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonDocument>

#include <cmath>

namespace hl2::gui {

namespace {
QString AdifField(const QString& name, const QString& value) {
    return QString("<%1:%2>%3").arg(name).arg(value.toUtf8().size()).arg(value);
}
} // namespace

QString StripAdifHeader(const QString& adif) {
    const int eoh = adif.indexOf("<EOH>", 0, Qt::CaseInsensitive);
    return eoh < 0 ? adif : adif.mid(eoh + 5).trimmed();
}

QString BuildEqslAdif(const QString& adif, const QString& user, const QString& password) {
    return "Transmission One SDR eQSL upload\n" + AdifField("EQSL_USER", user) + AdifField("EQSL_PSWD", password) +
           AdifField("PROGRAMID", "TransmissionOneSDR") + "<EOH>\n" + StripAdifHeader(adif) + "\n";
}

bool ParseEqslReply(const QString& html, QString* message) {
    // eQSL answers with an HTML page; the verdict is in a "Result:" line, e.g. "Result: 1 out of 1 records added".
    // Failures come back as "Error: No match on Username/Password" and similar.
    const int err = html.indexOf("Error:", 0, Qt::CaseInsensitive);
    if (err >= 0) {
        if (message) *message = html.mid(err, 120).section('<', 0, 0).section('\n', 0, 0).trimmed();
        return false;
    }
    const int res = html.indexOf("Result:", 0, Qt::CaseInsensitive);
    if (res >= 0) {
        const QString line = html.mid(res, 120).section('<', 0, 0).section('\n', 0, 0).trimmed();
        if (message) *message = line;
        // Duplicates are reported as warnings with 0 added; they are not a failure.
        return line.contains("added", Qt::CaseInsensitive) || line.contains("duplicate", Qt::CaseInsensitive);
    }
    if (message) *message = "unexpected reply from eQSL";
    return false;
}

QList<ClubLogField> BuildClubLogFields(const QString& email, const QString& appPassword, const QString& callsign, const QString& apiKey,
                                       const QString& adif) {
    return {{"email", email}, {"password", appPassword}, {"callsign", callsign}, {"api", apiKey}, {"adif", StripAdifHeader(adif)}};
}

QStringList BuildTqslArguments(const QString& adifPath, const QString& stationLocation) {
    // -a compliant: only sign QSOs inside the certificate's dates, -d: no date range dialog, -u: upload after signing,
    // -x: exit when finished, -l: station location by name.
    return {"-a", "compliant", "-d", "-u", "-x", "-l", stationLocation, adifPath};
}

QString DescribeTqslExit(int exitCode) {
    switch (exitCode) {
        case 0: return "uploaded";
        case 1: return "cancelled by the user";
        case 2: return "rejected by LoTW";
        case 3: return "unexpected reply from LoTW";
        case 4: return "TQSL reported an error (check the station location name)";
        case 5: return "TQSL could not start the upload";
        case 6: return "could not reach LoTW";
        case 7: return "no QSOs to upload (outside the certificate dates?)";
        case 8: return "some QSOs were duplicates or outside the certificate dates";
        default: return QString("TQSL exit code %1").arg(exitCode);
    }
}

QString FindTqslExecutable() {
    const QStringList candidates = {
        "C:/Program Files (x86)/TrustedQSL/tqsl.exe",
        "C:/Program Files/TrustedQSL/tqsl.exe",
    };
    for (const QString& c : candidates) {
        if (QFileInfo::exists(c)) return c;
    }
#ifndef _WIN32
    return QStandardPaths::findExecutable("tqsl");   // Linux: installed as a normal program
#endif
    return {};
}


QString ClusterDxDefaultUrl() { return QStringLiteral("https://clusterdx.org/New_ClusterDX/api/desktop/sync/push.php"); }

QJsonObject BuildClusterDxChange(const ClusterDxQso& q, bool autoSendEqsl, QString* error) {
    auto fail = [&](const QString& why) {
        if (error) *error = why;
        return QJsonObject();
    };
    QString call = q.call.toUpper();
    call.remove(' ');
    const QString mode = q.mode.trimmed().toUpper();
    if (call.isEmpty()) return fail("the contact has no callsign");
    if (q.qsoDate.size() != 8 || q.timeOn.size() < 4) return fail("the contact has no date or time");
    if (q.freqKhz <= 0.0) return fail("the contact has no frequency");
    if (mode.isEmpty()) return fail("the contact has no mode");
    const qint64 khz = static_cast<qint64>(std::floor(q.freqKhz + 0.001));   // ClusterDX keeps whole kHz, always rounded down (27264.9999 is 27265)
    const QString identity = QStringList{q.stationCall.toUpper(), call, q.qsoDate, q.timeOn, QString::number(khz), mode}.join('|');
    const QString uuid = QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex());
    QString remarks = q.comment.trimmed();
    if (q.powerW > 0.0) remarks += (remarks.isEmpty() ? QString() : QString("; ")) + QString("TX power: %1 W").arg(q.powerW, 0, 'g', 6);
    QJsonObject qso;
    qso["dxCallsign"] = call;
    qso["dxLocator"] = q.grid.trimmed().toUpper();
    qso["qsoDate"] = q.qsoDate.left(4) + "-" + q.qsoDate.mid(4, 2) + "-" + q.qsoDate.mid(6, 2);
    qso["qsoTime"] = q.timeOn.left(2) + ":" + q.timeOn.mid(2, 2);
    qso["frequencyKhz"] = QString::number(khz);
    qso["splitFrequencyKhz"] = "";
    qso["mode"] = mode;
    qso["rst"] = q.rst.trimmed();
    qso["workedStatus"] = "WKD";
    qso["path"] = "SP";
    qso["remarks"] = remarks;
    qso["sentQsl"] = "0000-00-00";
    qso["receivedQsl"] = "0000-00-00";
    qso["autoSendEqsl"] = autoSendEqsl;
    QJsonObject change;
    change["uuid"] = uuid;
    change["operation"] = "upsert";
    change["qso"] = qso;
    return change;
}

QByteArray BuildClusterDxPushBody(const QString& deviceId, const QJsonArray& changes) {
    QJsonObject body;
    body["deviceId"] = deviceId;
    body["changes"] = changes;
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

ClusterDxResult ParseClusterDxReply(const QByteArray& body, const QString& uuid, QString* message) {
    const QJsonObject reply = QJsonDocument::fromJson(body).object();
    for (const QJsonValue& v : reply.value("errors").toArray()) {
        const QJsonObject e = v.toObject();
        if (e.value("uuid").toString() == uuid) {
            if (message) *message = e.value("error").toString();
            return ClusterDxResult::Rejected;
        }
    }
    for (const QJsonValue& v : reply.value("accepted").toArray()) {
        if (v.toObject().value("uuid").toString() == uuid) return ClusterDxResult::Accepted;
    }
    if (message) *message = "the service did not confirm the contact";
    return ClusterDxResult::Unconfirmed;
}


QString ClusterDxRelatedUrl(const QString& apiUrl, const QString& relativePath) {
    const QUrl url(apiUrl);
    const QString marker = QStringLiteral("/api/desktop/");
    const int at = static_cast<int>(url.path().indexOf(marker, 0, Qt::CaseInsensitive));
    if (!url.isValid() || at < 0) return QString();
    return url.scheme() + "://" + url.authority() + url.path().left(at + static_cast<int>(marker.size())) + relativePath;
}

QList<ClusterDxSpot> ParseClusterDxSpots(const QByteArray& body, qint64* lastId, QString* error) {
    const QJsonObject reply = QJsonDocument::fromJson(body).object();
    if (reply.isEmpty() || !reply.value("ok").toBool()) {
        if (error) *error = reply.value("message").toString("unexpected answer from ClusterDX");
        return {};
    }
    QList<ClusterDxSpot> spots;
    for (const QJsonValue& v : reply.value("spots").toArray()) {
        const QJsonObject o = v.toObject();
        ClusterDxSpot s;
        s.id = o.value("id").toVariant().toLongLong();
        s.dx = o.value("dxCallsign").toString().trimmed().toUpper();
        s.submitter = o.value("submitter").toString().trimmed().toUpper();
        s.remarks = o.value("remarks").toString().trimmed();
        s.utc = o.value("utc").toString();
        s.createdAt = o.value("createdAt").toString();
        s.freqKhz = o.value("frequencyKhz").toVariant().toString().toDouble();   // text or number
        if (!s.dx.isEmpty() && s.freqKhz > 0.0) spots.append(s);
    }
    const qint64 last = reply.value("lastId").toVariant().toLongLong();
    if (lastId && last > 0) *lastId = last;
    return spots;
}

QByteArray BuildClusterDxSpotBody(const QString& dxCall, double freqKhz, const QString& remarks) {
    QString khz = QString::number(freqKhz, 'f', 3);
    while (khz.endsWith('0')) khz.chop(1);
    if (khz.endsWith('.')) khz.chop(1);
    QJsonObject body;
    body["dxCallsign"] = dxCall.trimmed().toUpper();
    body["frequencyKhz"] = khz;
    body["remarks"] = remarks.trimmed();
    body["source"] = "TransmissionOneSDR";
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

bool ParseClusterDxPushReply(const QByteArray& body, QString* message) {
    const QJsonObject reply = QJsonDocument::fromJson(body).object();
    if (message) *message = reply.value("message").toString();
    return reply.value("ok").toBool();
}


} // namespace hl2::gui
