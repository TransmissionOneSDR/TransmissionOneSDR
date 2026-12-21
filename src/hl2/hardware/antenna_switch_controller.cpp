#include "hl2/hardware/antenna_switch_controller.hpp"

#include <algorithm>
#include <cmath>

#include <QTimer>
#include <QWebSocket>

namespace hl2::hardware {

AntennaSwitchController::AntennaSwitchController(QObject* parent) : QObject(parent) {
    _reconnectTimer = new QTimer(this);
    _reconnectTimer->setSingleShot(true);
    connect(_reconnectTimer, &QTimer::timeout, this, [this] {
        if (!_manualDisconnect && !_lastIp.isEmpty()) Connect(_lastIp);
    });
}

AntennaSwitchController::~AntennaSwitchController() {
    _manualDisconnect = true;
    TeardownSocket();
}

void AntennaSwitchController::TeardownSocket() {
    if (_socket) {
        _socket->disconnect(this); // stop signals before destroying, avoids a spurious disconnected() firing ScheduleReconnect
        _socket->close();
        _socket.reset();
    }
}

void AntennaSwitchController::Connect(const QString& ip) {
    _lastIp = ip;
    _manualDisconnect = false;
    TeardownSocket();

    _socket = std::make_unique<QWebSocket>();
    _socket->setMaxAllowedIncomingMessageSize(256 * 1024);   // the device's messages are tiny
    _socket->setMaxAllowedIncomingFrameSize(256 * 1024);
    connect(_socket.get(), &QWebSocket::connected, this, [this] {
        _connected = true;
        _reconnectAttempts = 0;
        _lastSentBand = 0; // first SendBand after a fresh connect always goes out
        emit connectionStateChanged(true);
    });
    connect(_socket.get(), &QWebSocket::disconnected, this, [this] {
        if (!_connected) return; // already-known state guard
        _connected = false;
        emit connectionStateChanged(false);
        if (!_manualDisconnect) ScheduleReconnect();
    });
    connect(_socket.get(), &QWebSocket::textMessageReceived, this, [this](const QString& message) {
        if (_parser.ParseMessage(message)) emit stateUpdated();
    });
    connect(_socket.get(), QOverload<QAbstractSocket::SocketError>::of(&QWebSocket::errorOccurred), this,
            [this](QAbstractSocket::SocketError) {
                if (_connected) return; // real disconnect already handled via the disconnected() signal above
                if (!_manualDisconnect) ScheduleReconnect();
            });

    _socket->open(QUrl(QString("ws://%1/ws").arg(ip)));
}

void AntennaSwitchController::Disconnect() {
    _manualDisconnect = true;
    _reconnectTimer->stop();
    TeardownSocket();
    if (_connected) {
        _connected = false;
        emit connectionStateChanged(false);
    }
}

void AntennaSwitchController::ScheduleReconnect() {
    _reconnectAttempts++;
    // Real formula: min(30, 2 * 2^(attempts-1)) seconds
    // -> 2, 4, 8, 16, 30, 30, 30...
    const double delaySec = std::min(30.0, 2.0 * std::pow(2.0, _reconnectAttempts - 1));
    _reconnectTimer->start(static_cast<int>(delaySec * 1000.0));
}

void AntennaSwitchController::Send(const QString& json) {
    if (_socket && _connected) _socket->sendTextMessage(json);
}

bool AntennaSwitchController::SelectAntenna(int id) {
    if (ChangesBlocked()) return false;
    // A device can report an empty "states" array, so this can be -1: clamp(id, 0, -1) is undefined behaviour, hence the max.
    const int maxId = std::max(0, static_cast<int>(_parser.Current().States.size()) - 1);
    Send(QString(R"({"action":"toggle","id":%1})").arg(std::clamp(id, 0, maxId)));
    return true;
}

bool AntennaSwitchController::SetAuto(bool val) {
    if (ChangesBlocked()) return false;
    Send(QString(R"({"action":"setAuto","val":%1})").arg(val ? "true" : "false"));
    return true;
}

void AntennaSwitchController::SendBand(int band) {
    if (ChangesBlocked()) return;      // not remembered as sent, so the next call after transmit goes out
    if (band == _lastSentBand) return; // deduped
    _lastSentBand = band;
    Send(QString(R"({"action":"band","band":%1})").arg(band));
}

} // namespace hl2::hardware
