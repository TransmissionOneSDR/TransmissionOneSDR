#include "hl2/hardware/atr1000_controller.hpp"

#include <algorithm>
#include <cmath>

#include <QTimer>
#include <QWebSocket>

namespace hl2::hardware {

Atr1000Controller::Atr1000Controller(QObject* parent) : QObject(parent) {
    _reconnectTimer = new QTimer(this);
    _reconnectTimer->setSingleShot(true);
    connect(_reconnectTimer, &QTimer::timeout, this, [this] {
        if (!_manualDisconnect) Connect();
    });
}

Atr1000Controller::~Atr1000Controller() {
    _manualDisconnect = true;
    TeardownSocket();
}

void Atr1000Controller::TeardownSocket() {
    if (_socket) {
        _socket->disconnect(this); // stop signals before destroying, avoids a spurious disconnected() firing ScheduleReconnect
        _socket->close();
        _socket.reset();
    }
}

void Atr1000Controller::Connect() {
    _manualDisconnect = false;
    TeardownSocket();

    _socket = std::make_unique<QWebSocket>();
    _socket->setMaxAllowedIncomingMessageSize(256 * 1024);   // the device's messages are tiny
    _socket->setMaxAllowedIncomingFrameSize(256 * 1024);
    connect(_socket.get(), &QWebSocket::connected, this, [this] {
        _connected = true;
        _reconnectAttempts = 0;
        emit connectionStateChanged(true);
        // getTunerList - protocol parity only, this app never parses its
        // response (the user's own single ATR-1000 is already known/
        // configured on the ATR_Control.exe side, see this class's own
        // header remarks). No equivalent "get current quick-tune state"
        // request exists in the real protocol (confirmed - only
        // `quick_tune_state` PUSH events exist, no getter), so unlike the
        // earlier draft of this class, there's nothing to request here for
        // tune state - CurrentTuneState() simply starts idle and only
        // updates once a real quick_tune_state push arrives, which won't
        // happen until this app (or another client) actually starts a
        // tune. A tune already running from some other client before this
        // app connected would not be reflected until its next state
        // change - acceptable given this app's single-operator, single-
        // machine setup (see this class's own header remarks).
        Send("getTunerList");
    });
    connect(_socket.get(), &QWebSocket::disconnected, this, [this] {
        if (!_connected) return; // already-known state guard
        _connected = false;
        emit connectionStateChanged(false);
        if (!_manualDisconnect) ScheduleReconnect();
    });
    connect(_socket.get(), &QWebSocket::textMessageReceived, this, [this](const QString& message) {
        switch (_parser.ParseMessage(message)) {
            case Atr1000MessageKind::Meter:
                emit meterUpdated();
                break;
            case Atr1000MessageKind::TuneState:
                emit tuneStateChanged();
                break;
            case Atr1000MessageKind::Unrecognized:
                break;
        }
    });
    connect(_socket.get(), QOverload<QAbstractSocket::SocketError>::of(&QWebSocket::errorOccurred), this,
            [this](QAbstractSocket::SocketError) {
                // The real, expected/common case this class must fail
                // gracefully for - ATR_Control.exe simply isn't running
                // yet (connection refused), not a genuine hardware fault.
                if (_connected) return; // real disconnect already handled via the disconnected() signal above
                if (!_manualDisconnect) ScheduleReconnect();
            });

    _socket->open(QUrl(QString("ws://127.0.0.1:%1").arg(DefaultPort)));
}

void Atr1000Controller::Disconnect() {
    _manualDisconnect = true;
    _reconnectTimer->stop();
    TeardownSocket();
    if (_connected) {
        _connected = false;
        emit connectionStateChanged(false);
    }
}

void Atr1000Controller::ScheduleReconnect() {
    _reconnectAttempts++;
    // Same real formula as AntennaSwitchController::ScheduleReconnect:
    // min(30, 2 * 2^(attempts-1)) seconds -> 2, 4, 8, 16, 30, 30, 30...
    const double delaySec = std::min(30.0, 2.0 * std::pow(2.0, _reconnectAttempts - 1));
    _reconnectTimer->start(static_cast<int>(delaySec * 1000.0));
}

void Atr1000Controller::Send(const QString& cmd, const QString& paramsJson) {
    if (!_socket || !_connected) return;
    const QString msg = paramsJson.isEmpty() ? QString(R"({"cmd":"%1"})").arg(cmd)
                                              : QString(R"({"cmd":"%1","params":%2})").arg(cmd, paramsJson);
    _socket->sendTextMessage(msg);
}

void Atr1000Controller::StartTune() { Send("quickTune"); }

void Atr1000Controller::StopTune() { Send("stopQuickTune"); }

} // namespace hl2::hardware
