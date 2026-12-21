#include "hl2/tci/tci_discovery.hpp"

#include <QJsonDocument>
#include <QJsonObject>

namespace hl2::tci {

namespace {
const QByteArray kRequest = QByteArrayLiteral("TOSDR-DISCOVER 1");
const QByteArray kReplyPrefix = QByteArrayLiteral("TOSDR-HERE 1 ");
constexpr int kMaxDatagram = 512;
} // namespace

QByteArray BuildDiscoveryRequest() { return kRequest; }

bool IsDiscoveryRequest(const QByteArray& datagram) { return datagram.trimmed() == kRequest; }

QByteArray BuildDiscoveryReply(const DiscoveredPc& pc) {
    QJsonObject o;
    o["name"] = pc.name.left(64);
    o["port"] = static_cast<int>(pc.port);
    o["token"] = pc.tokenRequired;
    return kReplyPrefix + QJsonDocument(o).toJson(QJsonDocument::Compact);
}

std::optional<DiscoveredPc> ParseDiscoveryReply(const QByteArray& datagram) {
    if (datagram.size() > kMaxDatagram || !datagram.startsWith(kReplyPrefix)) return std::nullopt;
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(datagram.mid(kReplyPrefix.size()), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const QJsonObject o = doc.object();
    const int port = o.value("port").toInt(0);
    if (port < 1 || port > 65535) return std::nullopt;
    DiscoveredPc pc;
    pc.name = o.value("name").toString().left(64);
    pc.port = static_cast<quint16>(port);
    pc.tokenRequired = o.value("token").toBool(false);
    return pc;
}


namespace {
const QByteArray kPairPrefix = QByteArrayLiteral("TOSDR-PAIR 1 ");
const QByteArray kTokenPrefix = QByteArrayLiteral("TOSDR-TOKEN 1 ");
const QByteArray kDeniedPrefix = QByteArrayLiteral("TOSDR-DENIED 1 ");

std::optional<QJsonObject> JsonAfter(const QByteArray& datagram, const QByteArray& prefix) {
    if (datagram.size() > kMaxDatagram || !datagram.startsWith(prefix)) return std::nullopt;
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(datagram.mid(prefix.size()), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    return doc.object();
}

bool IsValidNonce(const QString& nonce) {
    if (nonce.size() < 8 || nonce.size() > 32) return false;
    for (const QChar c : nonce) {
        if (!c.isLetterOrNumber() || c.unicode() > 127) return false;
    }
    return true;
}
} // namespace

QByteArray BuildPairRequest(const PairRequest& request) {
    QJsonObject o;
    o["name"] = request.name.left(40);
    o["code"] = request.code;
    o["nonce"] = request.nonce;
    return kPairPrefix + QJsonDocument(o).toJson(QJsonDocument::Compact);
}

std::optional<PairRequest> ParsePairRequest(const QByteArray& datagram) {
    const auto o = JsonAfter(datagram, kPairPrefix);
    if (!o) return std::nullopt;
    PairRequest r;
    r.name = o->value("name").toString().simplified().left(40);
    r.code = o->value("code").toString();
    r.nonce = o->value("nonce").toString();
    if (r.name.isEmpty() || !IsValidNonce(r.nonce)) return std::nullopt;
    if (r.code.size() != 4) return std::nullopt;
    for (const QChar c : r.code) {
        if (c < QLatin1Char('0') || c > QLatin1Char('9')) return std::nullopt;
    }
    return r;
}

QByteArray BuildPairReply(const PairReply& reply) {
    QJsonObject o;
    o["nonce"] = reply.nonce;
    if (!reply.allowed) return kDeniedPrefix + QJsonDocument(o).toJson(QJsonDocument::Compact);
    o["token"] = reply.token;
    return kTokenPrefix + QJsonDocument(o).toJson(QJsonDocument::Compact);
}

std::optional<PairReply> ParsePairReply(const QByteArray& datagram) {
    PairReply r;
    if (const auto o = JsonAfter(datagram, kTokenPrefix)) {
        r.nonce = o->value("nonce").toString();
        r.token = o->value("token").toString();
        r.allowed = !r.token.isEmpty();
    } else if (const auto d = JsonAfter(datagram, kDeniedPrefix)) {
        r.nonce = d->value("nonce").toString();
    } else {
        return std::nullopt;
    }
    if (!IsValidNonce(r.nonce)) return std::nullopt;
    return r;
}

} // namespace hl2::tci
