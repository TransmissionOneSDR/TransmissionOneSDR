#include "wsjtx_link.hpp"

#include <QHostAddress>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QUdpSocket>

namespace hl2::gui {

WsjtxLink::WsjtxLink(Handlers handlers, QObject* parent) : QObject(parent), _handlers(std::move(handlers)) {}

bool WsjtxLink::Start(const QString& address, quint16 port) {
    Stop();
    const QHostAddress wanted(address.trimmed());
    if (wanted.isNull() || wanted.protocol() != QAbstractSocket::IPv4Protocol) {
        _statusText = QStringLiteral("Not listening: \"%1\" is not an IPv4 address.").arg(address);
        return false;
    }

    auto* socket = new QUdpSocket(this);
    bool ok = false;
    if (wanted.isMulticast()) {
        ok = socket->bind(QHostAddress(QHostAddress::AnyIPv4), port, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint);
        if (ok) {
            // Joined on every adapter, loopback included: which one the sender uses is its own setting.
            bool joined = false;
            for (const QNetworkInterface& adapter : QNetworkInterface::allInterfaces())
                joined = socket->joinMulticastGroup(wanted, adapter) || joined;
            ok = joined;
        }
    } else {
        ok = socket->bind(wanted, port, QUdpSocket::DontShareAddress);
    }
    if (!ok) {
        _statusText = QStringLiteral("Not listening on %1 port %2: %3. Another program may already be using it.")
                          .arg(wanted.toString()).arg(port).arg(socket->errorString());
        delete socket;
        return false;
    }

    _socket = socket;
    connect(_socket, &QUdpSocket::readyRead, this, [this] { ReadPending(); });
    _statusText = QStringLiteral("Listening on %1 port %2. Nothing received yet.").arg(wanted.toString()).arg(_socket->localPort());
    return true;
}

void WsjtxLink::Stop() {
    if (_socket) {
        _socket->close();
        _socket->deleteLater();
        _socket = nullptr;
    }
    _senders.clear();
    _statusText = QStringLiteral("Off");
}

quint16 WsjtxLink::Port() const { return _socket ? _socket->localPort() : 0; }

void WsjtxLink::ReadPending() {
    // _socket is read again each time round: a handler may stop the link.
    while (_socket && _socket->hasPendingDatagrams()) {
        const auto message = ParseWsjtxLinkDatagram(_socket->receiveDatagram().data());
        if (!message) continue;
        _statusText = QStringLiteral("Receiving from %1.").arg(message->sender.left(40));

        // A stream of made-up sender names must not grow the table without end.
        if (_senders.size() > 16 && !_senders.contains(message->sender)) _senders.clear();

        switch (message->type) {
        case WsjtxLinkMessage::Type::Status: {
            const WsjtxLinkMessage previous = _senders.value(message->sender);
            _senders.insert(message->sender, *message);
            if (_handlers.status) _handlers.status(*message, previous);
            break;
        }
        case WsjtxLinkMessage::Type::Decode:
            if (_handlers.decode) _handlers.decode(*message, _senders.value(message->sender));
            break;
        case WsjtxLinkMessage::Type::LoggedAdif:
            if (_handlers.loggedContact) _handlers.loggedContact(message->adif);
            break;
        }
    }
}

} // namespace hl2::gui
