#include "wsjtx_link_protocol.hpp"

#include <QDataStream>
#include <QIODevice>
#include <QRegularExpression>
#include <QStringList>

namespace hl2::gui {
namespace {

constexpr quint32 kMagic = 0xadbccbda;
constexpr quint32 kStatus = 1;
constexpr quint32 kDecode = 2;
constexpr quint32 kLoggedAdif = 12;

/// Strings travel as a 32-bit length then UTF-8 bytes; 0xffffffff is "no string". The length is checked against what is left before
/// anything is allocated, since any program on the network can send to the port.
QByteArray ReadBytes(QDataStream& in) {
    quint32 length = 0;
    in >> length;
    if (in.status() != QDataStream::Ok || length == 0xffffffffu) return {};
    if (static_cast<qint64>(length) > in.device()->bytesAvailable()) {
        in.setStatus(QDataStream::ReadPastEnd);
        return {};
    }
    QByteArray bytes(static_cast<qsizetype>(length), Qt::Uninitialized);
    in.readRawData(bytes.data(), static_cast<int>(length));
    return bytes;
}

QString ReadText(QDataStream& in) { return QString::fromUtf8(ReadBytes(in)); }

bool LooksLikeCall(const QString& token) {
    static const QRegularExpression pattern(QStringLiteral("^(?=.*[A-Z])(?=.*[0-9])[A-Z0-9/]{3,11}$"));
    return pattern.match(token).hasMatch();
}

bool LooksLikeGridSquare(const QString& token) {
    static const QRegularExpression pattern(QStringLiteral("^[A-R]{2}[0-9]{2}$"));
    return token != QLatin1String("RR73") && pattern.match(token).hasMatch();
}

} // namespace

std::optional<WsjtxLinkMessage> ParseWsjtxLinkDatagram(const QByteArray& datagram) {
    QDataStream in(datagram);
    in.setVersion(QDataStream::Qt_5_4);
    quint32 magic = 0, schema = 0, type = 0;
    in >> magic >> schema >> type;
    if (in.status() != QDataStream::Ok || magic != kMagic || schema < 2 || schema > 3) return std::nullopt;

    WsjtxLinkMessage out;
    out.sender = ReadText(in);

    if (type == kStatus) {
        out.type = WsjtxLinkMessage::Type::Status;
        in >> out.dialHz;
        out.mode = ReadText(in);
        out.dxCall = ReadText(in);
        ReadText(in);                       // report
        ReadText(in);                       // Tx mode
        bool txEnabled = false, transmitting = false, decoding = false;
        quint32 rxDf = 0, txDf = 0;
        in >> txEnabled >> transmitting >> decoding >> rxDf >> txDf;
        ReadText(in);                       // own call
        ReadText(in);                       // own grid
        if (in.status() != QDataStream::Ok) return std::nullopt;
        // The DX grid is the last field read; an older sender that stops short of it is still a good status.
        out.dxGrid = ReadText(in);
        return out;
    }

    if (type == kDecode) {
        out.type = WsjtxLinkMessage::Type::Decode;
        qint32 snr = 0;
        double deltaTime = 0.0;
        quint32 ms = 0, tone = 0;
        in >> out.isNew >> ms >> snr >> deltaTime >> tone;
        ReadText(in);                       // one-character mode mark; the status message carries the mode's name
        out.message = ReadText(in);
        if (in.status() != QDataStream::Ok) return std::nullopt;
        bool lowConfidence = false;
        in >> lowConfidence >> out.offAir;  // both absent from older senders: false
        out.msSinceMidnight = ms;
        out.snrDb = snr;
        out.toneHz = tone;
        return out;
    }

    if (type == kLoggedAdif) {
        out.type = WsjtxLinkMessage::Type::LoggedAdif;
        out.adif = ReadBytes(in);
        if (in.status() != QDataStream::Ok || out.adif.isEmpty()) return std::nullopt;
        return out;
    }

    return std::nullopt;
}

std::optional<WsjtxLinkStation> SenderOfDecodedMessage(const QString& message) {
    const QStringList tokens = message.toUpper().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (tokens.size() < 2) return std::nullopt;

    int at = 1;                                                             // "TO FROM ..."
    if (tokens[0] == QLatin1String("CQ") && !LooksLikeCall(tokens[1])) at = 2;   // "CQ DX FROM ...", "CQ POTA FROM ..."
    if (at >= tokens.size()) return std::nullopt;

    QString call = tokens[at];
    call.remove(QLatin1Char('<')).remove(QLatin1Char('>'));
    if (!LooksLikeCall(call)) return std::nullopt;

    WsjtxLinkStation station{call, {}};
    if (at + 1 < tokens.size() && LooksLikeGridSquare(tokens[at + 1])) station.grid = tokens[at + 1];
    return station;
}

} // namespace hl2::gui
