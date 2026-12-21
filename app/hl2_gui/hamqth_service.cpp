#include "hamqth_service.hpp"

#include <QMap>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QUrl>
#include <QUrlQuery>
#include <QXmlStreamReader>

namespace hl2::gui {

namespace {
constexpr const char* kApiUrl = "https://www.hamqth.com/xml.php";

/// Pulls every direct child element's text out of a HamQTH <search> or
/// <session> block into a name->value map - simpler than hand-rolling a
/// field-by-field QXmlStreamReader walk for a handful of optional fields
/// whose presence varies per member profile.
QMap<QString, QString> ParseFlatXmlBlock(const QByteArray& body, const QString& blockName) {
    QMap<QString, QString> fields;
    QXmlStreamReader reader(body);
    bool inBlock = false;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement()) {
            if (reader.name().toString() == blockName) {
                inBlock = true;
            } else if (inBlock) {
                fields[reader.name().toString()] = reader.readElementText();
            }
        } else if (reader.isEndElement() && reader.name().toString() == blockName) {
            break;
        }
    }
    return fields;
}
} // namespace

HamQthService::HamQthService(QObject* parent) : QObject(parent), _network(new QNetworkAccessManager(this)) {}

bool HamQthService::HasCredentials() const { return !Username().isEmpty() && !Password().isEmpty(); }

void HamQthService::SetCredentials(const QString& username, const QString& password) {
    QSettings settings;
    settings.setValue("logbook/hamqthUsername", username);
    settings.setValue("logbook/hamqthPassword", password);
    _sessionId.clear(); // credentials changed - the cached session (if any) belongs to the old login
}

QString HamQthService::Username() const { return QSettings().value("logbook/hamqthUsername").toString(); }
QString HamQthService::Password() const { return QSettings().value("logbook/hamqthPassword").toString(); }

void HamQthService::Lookup(const QString& callsign) {
    if (callsign.trimmed().isEmpty()) {
        emit LookupFailed(callsign, "No callsign to look up.");
        return;
    }
    if (!HasCredentials()) {
        emit LookupFailed(callsign, "No HamQTH login saved - set one via \"HamQTH Login...\" first (free account at hamqth.com).");
        return;
    }
    if (_sessionId.isEmpty()) {
        RequestSession(callsign);
    } else {
        RequestLookup(callsign);
    }
}

void HamQthService::RequestSession(const QString& pendingCallsign) {
    QUrl url(kApiUrl);
    QUrlQuery query;
    query.addQueryItem("u", Username());
    query.addQueryItem("p", Password());
    url.setQuery(query);
    QNetworkRequest request{url};
    request.setHeader(QNetworkRequest::UserAgentHeader, "TransmissionOneSDR/0.1 (HamQTH lookup)");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);   // the sign-in never follows to another site
    request.setTransferTimeout(15000);
    QNetworkReply* reply = _network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, pendingCallsign]() { OnSessionReply(reply, pendingCallsign); });
}

void HamQthService::OnSessionReply(QNetworkReply* reply, QString pendingCallsign) {
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        emit LookupFailed(pendingCallsign, "Could not reach HamQTH.");
        return;
    }
    const QByteArray body = reply->readAll();
    // HamQTH's own real error shape puts <error> as a sibling of
    // <session_id> inside the SAME <session> block (not a separate top-
    // level element), so one parse of the block covers both cases.
    auto session = ParseFlatXmlBlock(body, "session");
    QString sessionId = session.value("session_id");
    if (sessionId.isEmpty()) {
        QString reason = session.value("error");
        emit LookupFailed(pendingCallsign, reason.isEmpty() ? "HamQTH login failed - check your saved username/password." : reason);
        return;
    }
    _sessionId = sessionId;
    RequestLookup(pendingCallsign);
}

void HamQthService::RequestLookup(const QString& callsign) {
    QUrl url(kApiUrl);
    QUrlQuery query;
    query.addQueryItem("id", _sessionId);
    query.addQueryItem("callsign", callsign);
    query.addQueryItem("prg", "TransmissionOneSDR");
    url.setQuery(query);
    QNetworkRequest request{url};
    request.setHeader(QNetworkRequest::UserAgentHeader, "TransmissionOneSDR/0.1 (HamQTH lookup)");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);   // the sign-in never follows to another site
    request.setTransferTimeout(15000);
    QNetworkReply* reply = _network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, callsign]() { OnLookupReply(reply, callsign); });
}

void HamQthService::OnLookupReply(QNetworkReply* reply, QString callsign) {
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        emit LookupFailed(callsign, "Could not reach HamQTH.");
        return;
    }
    const QByteArray body = reply->readAll();
    auto fields = ParseFlatXmlBlock(body, "search");
    if (fields.isEmpty() || !fields.value("error").isEmpty()) {
        // A session that expired mid-use looks like an <error> here too
        // (HamQTH's own "session does not exist or expired" message) -
        // clear the cached id so the NEXT lookup re-authenticates instead
        // of repeating the same failure forever.
        QString error = fields.value("error");
        if (error.contains("session", Qt::CaseInsensitive)) _sessionId.clear();
        emit LookupFailed(callsign, error.isEmpty() ? "Callsign not found on HamQTH." : error);
        return;
    }
    emit LookupSucceeded(callsign, fields.value("nick"), fields.value("qth"), fields.value("grid"), fields.value("adr_country"));
}

} // namespace hl2::gui
