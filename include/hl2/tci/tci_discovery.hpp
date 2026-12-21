#pragma once

#include <optional>

#include <QByteArray>
#include <QString>
#include <QtGlobal>

// Phone discovery (2026-10-09): lets the phone app find this PC on the home network instead of the operator typing its address.
// The phone broadcasts one small UDP datagram to port 50002; the server answers the sender (and only the sender) with its name, the
// TCI port and whether an access token is needed. It never reveals the token itself, and it only answers peers on the local network
// (the same rule as the TCI connection itself - see tci_access_policy.hpp). Wire format, mirrored in the phone app (Discovery.kt):
//   request:  "TOSDR-DISCOVER 1"
//   reply:    "TOSDR-HERE 1 {"name":"<PC name>","port":50001,"token":true}"
namespace hl2::tci {

constexpr quint16 kDiscoveryPort = 50002;

struct DiscoveredPc {
    QString name;
    quint16 port = 0;
    bool tokenRequired = false;
};

[[nodiscard]] QByteArray BuildDiscoveryRequest();
[[nodiscard]] bool IsDiscoveryRequest(const QByteArray& datagram);
[[nodiscard]] QByteArray BuildDiscoveryReply(const DiscoveredPc& pc);
/// nullopt for anything that is not a well-formed reply (the network is untrusted).
[[nodiscard]] std::optional<DiscoveredPc> ParseDiscoveryReply(const QByteArray& datagram);


// Pairing: how the phone gets the access token without typing it. The phone sends a PAIR request (its name, a 4-digit code it also
// shows on its own screen, and a random nonce). The PC shows "phone X wants to connect, code N - Allow?" and only if the operator
// clicks Allow does it answer, to the sender only, with the token; otherwise it answers "denied" or stays silent. The code lets the
// operator see the request on the PC is the one just made on the phone. Wire format (also mirrored in Discovery.kt):
//   request:  "TOSDR-PAIR 1 {"name":"Pixel 8","code":"4821","nonce":"9f3c..."}"
//   allowed:  "TOSDR-TOKEN 1 {"nonce":"9f3c...","token":"..."}"
//   denied:   "TOSDR-DENIED 1 {"nonce":"9f3c..."}"
struct PairRequest {
    QString name;
    QString code;    // exactly 4 digits
    QString nonce;   // 8-32 letters or digits
};

struct PairReply {
    QString nonce;
    bool allowed = false;
    QString token;   // only when allowed
};

[[nodiscard]] QByteArray BuildPairRequest(const PairRequest& request);
[[nodiscard]] std::optional<PairRequest> ParsePairRequest(const QByteArray& datagram);
[[nodiscard]] QByteArray BuildPairReply(const PairReply& reply);
[[nodiscard]] std::optional<PairReply> ParsePairReply(const QByteArray& datagram);

} // namespace hl2::tci
