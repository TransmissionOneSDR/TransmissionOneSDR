#pragma once

#include "wsjtx_link_protocol.hpp"

#include <QHash>
#include <QObject>
#include <QString>
#include <functional>

class QUdpSocket;

namespace hl2::gui {

/// Listens for WSJT-X Link messages on one UDP address and port. It only receives: nothing is ever sent.
class WsjtxLink : public QObject {
public:
    struct Handlers {
        /// A status from a sender; `previous` is what that sender last reported (default-made the first time).
        std::function<void(const WsjtxLinkMessage& status, const WsjtxLinkMessage& previous)> status;
        /// A decode, with the same sender's latest status.
        std::function<void(const WsjtxLinkMessage& decode, const WsjtxLinkMessage& status)> decode;
        std::function<void(const QByteArray& adif)> loggedContact;
    };

    explicit WsjtxLink(Handlers handlers, QObject* parent = nullptr);

    /// Stops any earlier listening first. A multicast address (224.x to 239.x) is joined, so several programs can share it.
    bool Start(const QString& address, quint16 port);
    void Stop();
    /// One plain sentence for the settings page.
    [[nodiscard]] QString StatusText() const { return _statusText; }
    [[nodiscard]] quint16 Port() const;

private:
    void ReadPending();

    Handlers _handlers;
    QUdpSocket* _socket = nullptr;
    QHash<QString, WsjtxLinkMessage> _senders;
    QString _statusText = QStringLiteral("Off");
};

} // namespace hl2::gui
