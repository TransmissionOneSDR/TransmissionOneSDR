#include "hl2/tci/tci_access_policy.hpp"

#include <QRandomGenerator>
#include <QUrlQuery>

namespace hl2::tci {

bool IsLocalNetworkAddress(const QHostAddress& address) {
    if (address.isNull()) return false;

    // Dual-stack sockets present an IPv4 client as ::ffff:a.b.c.d - judge it
    // by its real IPv4 address, not as an (otherwise unrecognised) IPv6 one.
    bool isMappedIpv4 = false;
    const quint32 mapped = address.toIPv4Address(&isMappedIpv4);
    if (isMappedIpv4) {
        const quint8 a = static_cast<quint8>(mapped >> 24);
        const quint8 b = static_cast<quint8>((mapped >> 16) & 0xFF);
        if (a == 127) return true;                        // loopback
        if (a == 10) return true;                         // 10.0.0.0/8
        if (a == 172 && b >= 16 && b <= 31) return true;  // 172.16.0.0/12
        if (a == 192 && b == 168) return true;            // 192.168.0.0/16
        if (a == 169 && b == 254) return true;            // link-local
        return false;
    }

    if (address.isLoopback()) return true; // ::1
    const Q_IPV6ADDR v6 = address.toIPv6Address();
    if ((v6[0] & 0xFE) == 0xFC) return true;                      // fc00::/7 unique local
    if (v6[0] == 0xFE && (v6[1] & 0xC0) == 0x80) return true;     // fe80::/10 link-local
    return false;
}

bool IsTailscaleAddress(const QHostAddress& address) {
    if (address.isNull()) return false;
    bool isIpv4 = false;
    const quint32 v4 = address.toIPv4Address(&isIpv4); // also unwraps ::ffff:a.b.c.d
    if (!isIpv4) return false;
    return (v4 & 0xFFC00000u) == 0x64400000u; // 100.64.0.0/10
}

PeerVerdict JudgePeer(const QHostAddress& address, bool allowTailscale, bool tokenConfigured) {
    if (IsLocalNetworkAddress(address)) return PeerVerdict::Allowed;
    if (allowTailscale && IsTailscaleAddress(address)) {
        return tokenConfigured ? PeerVerdict::Allowed : PeerVerdict::TokenRequiredForRemote;
    }
    return PeerVerdict::OutsideLocalNetwork;
}

bool TokenMatches(const QString& supplied, const QString& expected) {
    if (expected.isEmpty()) return false;
    const QByteArray a = supplied.toUtf8();
    const QByteArray b = expected.toUtf8();
    // Fold the length difference in and always walk the full expected length,
    // so neither a short nor a long guess returns early.
    unsigned diff = static_cast<unsigned>(a.size() ^ b.size());
    for (int i = 0; i < b.size(); i++) {
        const unsigned char ca = i < a.size() ? static_cast<unsigned char>(a[i]) : 0;
        diff |= ca ^ static_cast<unsigned char>(b[i]);
    }
    return diff == 0;
}

QString TokenFromUrl(const QUrl& url) { return QUrlQuery(url).queryItemValue("token", QUrl::FullyDecoded); }

bool IsDialRequest(const QUrl& url, const QString& origin) {
    return origin.isEmpty() && QUrlQuery(url).queryItemValue("client") == "t1dial";
}

bool IsLocalDialRequest(const QHostAddress& peer, const QUrl& url, const QString& origin) {
    bool mapped = false;   // a dual-stack socket presents an IPv4 peer as ::ffff:a.b.c.d
    const quint32 v4 = peer.toIPv4Address(&mapped);
    const bool thisPc = mapped ? (v4 >> 24) == 127 : peer.isLoopback();
    return thisPc && IsDialRequest(url, origin);
}

bool IsLocalDialCommand(const std::string& name) {
    return name == "vfo" || name == "rx_volume" || name == "rx_sensors_enable" || name == "tx_sensors_enable" ||
           name == "nn_hw_get" || name == "nn_rot_go" || name == "nn_rot_stop" || name == "nn_dial_face" ||
           // receiver settings the dial adjusts (RX1 only is acted on by the server; none of these can transmit or switch RF hardware)
           name == "rx_filter_width_ex" || name == "agc_mode" || name == "sql_enable" || name == "sql_level" ||
           name == "rx_nb_enable_ex" || name == "rx_nr_enable" || name == "rx_anf_enable";
}

bool IsInternetWebOrigin(const QString& origin) {
    if (origin.isEmpty()) return false;
    const QUrl url(origin, QUrl::StrictMode);
    if (url.scheme() == "file") return false;
    const QString host = url.host().toLower();
    if (!url.isValid() || host.isEmpty()) return true;
    const QHostAddress address(host);
    if (!address.isNull()) return !IsLocalNetworkAddress(address);
    // A name: this PC, a name without a dot (a machine on the home network) or an mDNS ".local" name.
    return host != "localhost" && !host.endsWith(".localhost") && !host.endsWith(".local") && host.contains('.');
}

QString GenerateAccessToken() {
    QString token;
    token.reserve(32);
    QRandomGenerator* rng = QRandomGenerator::system();
    for (int i = 0; i < 4; i++) token += QString("%1").arg(rng->generate(), 8, 16, QChar('0'));
    return token;
}

} // namespace hl2::tci
