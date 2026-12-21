#pragma once

#include <QByteArray>
#include <QString>
#include <cstdint>
#include <optional>

/// WSJT-X Link: reading the UDP messages that WSJT-X (and programs that copy it, such as JTDX) send while they run.
/// Pure functions, no sockets. Only the three messages the app acts on are read.
namespace hl2::gui {

struct WsjtxLinkMessage {
    enum class Type { Status, Decode, LoggedAdif };
    Type type = Type::Status;
    QString sender;              ///< the sending program's own id, e.g. "WSJT-X"

    // Status
    quint64 dialHz = 0;
    QString mode;                ///< e.g. "FT8"
    QString dxCall;
    QString dxGrid;

    // Decode
    bool isNew = false;          ///< false = an old decode sent again on request
    bool offAir = false;         ///< true = decoded from a recording, not received
    std::uint32_t msSinceMidnight = 0;
    int snrDb = 0;
    std::uint32_t toneHz = 0;
    QString message;

    // LoggedAdif
    QByteArray adif;
};

/// Nothing for a datagram that is not one of these, is cut short, or is not from this protocol at all.
[[nodiscard]] std::optional<WsjtxLinkMessage> ParseWsjtxLinkDatagram(const QByteArray& datagram);

struct WsjtxLinkStation {
    QString call;
    QString grid;                ///< empty when the message carries none
};

/// The station that SENT a decoded FT8/FT4-style message ("CQ DX K1ABC FN42", "G4XYZ K1ABC -10").
[[nodiscard]] std::optional<WsjtxLinkStation> SenderOfDecodedMessage(const QString& message);

} // namespace hl2::gui
