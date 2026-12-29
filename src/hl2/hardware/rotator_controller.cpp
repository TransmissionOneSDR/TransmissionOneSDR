#include "hl2/hardware/rotator_controller.hpp"

#include <algorithm>
#include <cmath>

#include <QHostAddress>
#include <QNetworkDatagram>
#include <QSerialPort>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QTimer>

namespace hl2::hardware {

namespace {
constexpr int kPollIntervalMs = 1000;
constexpr int kDemoTickMs = 100;
constexpr double kDemoDegreesPerSecond = 6.0;
} // namespace

RotatorController::RotatorController(QObject* parent) : QObject(parent) {
    _pollTimer = new QTimer(this);
    connect(_pollTimer, &QTimer::timeout, this, [this] {
        if (_udp && _connected && ++_unanswered > 5) {
            _azimuthKnown = false;
            SetConnected(false);   // it has stopped answering; the asking goes on, and an answer connects again
        }
        Send(RotatorQueryCommand(_protocol));
    });

    _demoTimer = new QTimer(this);
    connect(_demoTimer, &QTimer::timeout, this, [this] { DemoTick(); });

    _reconnectTimer = new QTimer(this);
    _reconnectTimer->setSingleShot(true);
    connect(_reconnectTimer, &QTimer::timeout, this, [this] {
        if (!_manualDisconnect && !_lastPortName.isEmpty()) Connect(_lastPortName, _lastBaud);
    });
}

RotatorController::~RotatorController() {
    _manualDisconnect = true;
    TeardownPort();
}

void RotatorController::TeardownPort() {
    _pollTimer->stop();
    if (_port) {
        _port->disconnect(this);
        _port->close();
        _port.reset();
    }
    if (_tcp) {
        _tcp->disconnect(this);
        _tcp->abort();
        _tcp.release()->deleteLater();
    }
    if (_udp) {
        _udp->disconnect(this);
        _udp->close();
        _udp.release()->deleteLater();
    }
    _rxBuffer.clear();
    _azimuthKnown = false;
    _jog = 0;
}

void RotatorController::Connect(const QString& portName, int baud) {
    if (_demo) {
        _demo = false;
        _demoTimer->stop();
        _connected = false;
    }
    _lastPortName = portName;
    _lastBaud = baud;
    _manualDisconnect = false;
    TeardownPort();

    if (RotatorUsesNetwork(_protocol)) {
        OpenNetwork(portName);
        return;
    }

    _port = std::make_unique<QSerialPort>();
    _port->setPortName(portName);
    _port->setBaudRate(baud);
    _port->setDataBits(QSerialPort::Data8);
    _port->setParity(QSerialPort::NoParity);
    _port->setStopBits(QSerialPort::OneStop);

    if (!_port->open(QIODevice::ReadWrite)) {
        _port.reset();
        if (!_manualDisconnect) ScheduleReconnect();
        return;
    }

    connect(_port.get(), &QSerialPort::readyRead, this, [this] {
        _rxBuffer += _port->readAll();
        ReadReplies();
    });
    connect(_port.get(), &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError error) {
        if (error == QSerialPort::NoError) return;
        HandleUnexpectedDisconnect();
    });

    _connected = true;
    _reconnectAttempts = 0;
    emit connectionStateChanged(true);
    StartPoll();
}

void RotatorController::StartPoll() {
    Send(RotatorQueryCommand(_protocol));
    _pollTimer->start(kPollIntervalMs);
}

void RotatorController::SetConnected(bool connected) {
    if (_connected == connected) return;
    _connected = connected;
    emit connectionStateChanged(connected);
}

void RotatorController::SetProtocol(RotatorProtocol protocol) {
    if (protocol == _protocol) return;
    if (!_demo) Disconnect();
    _protocol = protocol;
}

void RotatorController::SetCalibration(const RotatorCalibration& calibration) {
    _calibration = calibration;
    if (_azimuthKnown) emit statusUpdated();
}

RotatorStatus RotatorController::Current() const {
    RotatorStatus status;
    status.azimuthKnown = _azimuthKnown;
    status.azimuthDeg = _azimuthKnown ? _calibration.ToAntenna(_rotatorDeg) : 0;
    return status;
}

void RotatorController::ReadReplies() {
    for (;;) {
        int sep = -1;
        for (int i = 0; i < _rxBuffer.size(); i++) {
            if (_rxBuffer[i] == '\n' || _rxBuffer[i] == '\r') { sep = i; break; }
        }
        // A DCU-1 answers ";ddd" with no line end: take those four characters as they are.
        if (sep < 0 && _protocol == RotatorProtocol::Dcu1 && _rxBuffer.size() >= 4) {
            const int at = _rxBuffer.indexOf(';');
            if (at >= 0 && _rxBuffer.size() >= at + 4) {
                const QByteArray reply = _rxBuffer.mid(at, 4);
                _rxBuffer.remove(0, at + 4);
                if (const auto heading = ParseRotatorReply(_protocol, reply.toStdString())) HandleHeading(*heading);
                continue;
            }
        }
        if (sep < 0) break;
        const QByteArray line = _rxBuffer.left(sep);
        _rxBuffer.remove(0, sep + 1);
        if (line.isEmpty()) continue;
        if (const auto heading = ParseRotatorReply(_protocol, line.toStdString())) HandleHeading(*heading);
    }
    if (_rxBuffer.size() > 4096) _rxBuffer.clear();   // a device that never sends a line end must not grow this without bound
}

void RotatorController::HandleHeading(int rotatorDeg) {
    _rotatorDeg = rotatorDeg;
    _azimuthKnown = true;
    _unanswered = 0;
    // A turn-until-stopped command knows nothing of the limits, so stop it here.
    if (_jog != 0 && _calibration.Limited() && (_jog > 0 ? rotatorDeg >= _calibration.maxDeg : rotatorDeg <= _calibration.minDeg)) Stop();
    emit statusUpdated();
}

void RotatorController::OpenNetwork(const QString& address) {
    QString host = address.trimmed();
    int port = RotatorDefaultNetworkPort(_protocol);
    const int colon = host.lastIndexOf(':');
    if (colon >= 0) {
        bool ok = false;
        const int typed = host.mid(colon + 1).toInt(&ok);
        if (ok && typed > 0 && typed < 65536) port = typed;
        host = host.left(colon);
    }
    if (host.isEmpty() || host.compare("localhost", Qt::CaseInsensitive) == 0) host = "127.0.0.1";

    if (_protocol == RotatorProtocol::Rotctld) {
        _tcp = std::make_unique<QTcpSocket>();
        connect(_tcp.get(), &QTcpSocket::connected, this, [this] {
            _reconnectAttempts = 0;
            SetConnected(true);
            StartPoll();
        });
        connect(_tcp.get(), &QTcpSocket::readyRead, this, [this] {
            _rxBuffer += _tcp->readAll();
            ReadReplies();
        });
        connect(_tcp.get(), &QTcpSocket::errorOccurred, this, [this] {
            if (_connected) HandleUnexpectedDisconnect();
            else if (!_manualDisconnect) ScheduleReconnect();
        });
        _tcp->connectToHost(host, static_cast<quint16>(port));
        return;
    }

    // PstRotator listens on `port` and answers on the port above it. UDP has no connection: "connected" means it has answered.
    _udpHost = host;
    _udpPort = port;
    _udp = std::make_unique<QUdpSocket>();
    if (port > 65534 || !_udp->bind(QHostAddress::AnyIPv4, static_cast<quint16>(port + 1))) {
        _udp.reset();
        ScheduleReconnect();
        return;
    }
    connect(_udp.get(), &QUdpSocket::readyRead, this, [this] {
        while (_udp && _udp->hasPendingDatagrams()) {
            const QNetworkDatagram datagram = _udp->receiveDatagram();
            // Only the PstRotator that was named may set the heading.
            const QHostAddress expected(_udpHost);
            if (!expected.isNull() && !datagram.senderAddress().isEqual(expected, QHostAddress::TolerantConversion)) continue;
            const auto heading = ParseRotatorReply(_protocol, datagram.data().toStdString());
            if (!heading) continue;
            SetConnected(true);
            HandleHeading(*heading);
        }
    });
    StartPoll();
}

void RotatorController::Disconnect() {
    _manualDisconnect = true;
    _reconnectTimer->stop();
    _demo = false;
    _demoTimer->stop();
    TeardownPort();
    SetConnected(false);
}

void RotatorController::HandleUnexpectedDisconnect() {
    if (!_connected) return;
    // Runs from the port's own errorOccurred signal: the QSerialPort must not be deleted while it is still emitting (see JumaController).
    _pollTimer->stop();
    _rxBuffer.clear();
    if (_port) {
        _port->disconnect(this);
        _port->close();
        _port.release()->deleteLater();
    }
    if (_tcp) {
        _tcp->disconnect(this);
        _tcp->abort();
        _tcp.release()->deleteLater();
    }
    _azimuthKnown = false;
    _jog = 0;
    _connected = false;
    emit connectionStateChanged(false);
    if (!_manualDisconnect) ScheduleReconnect();
}

void RotatorController::ScheduleReconnect() {
    _reconnectAttempts++;
    // Same formula as JumaController::ScheduleReconnect - 2^attempts
    // seconds, capped at 30.
    const double delaySec = std::min(30.0, std::pow(2.0, _reconnectAttempts));
    _reconnectTimer->start(static_cast<int>(delaySec * 1000.0));
}

void RotatorController::StartDemo() {
    _manualDisconnect = true;
    _reconnectTimer->stop();
    TeardownPort();
    _demo = true;
    _demoAzimuth = 225.0;
    _demoTarget = -1;
    _demoJog = 0;
    _demoShown = -1;
    _targetAzimuthDeg = _calibration.ToAntenna(225);
    const bool wasConnected = _connected;
    _connected = true;
    if (!wasConnected) emit connectionStateChanged(true);
    DemoPublish(true);
    _demoTimer->start(kDemoTickMs);
}

// The simulated rotator's side of the GS-232B conversation.
void RotatorController::DemoCommand(const QString& cmd) {
    if (cmd == "C") {
        DemoPublish(true);
    } else if (cmd.size() == 4 && cmd[0] == 'M') {
        bool ok = false;
        const int target = cmd.mid(1).toInt(&ok);
        if (ok) {
            _demoTarget = std::clamp(target, 0, 359);
            _demoJog = 0;
        }
    } else if (cmd == "R") {
        _demoJog = 1;
        _demoTarget = -1;
    } else if (cmd == "L") {
        _demoJog = -1;
        _demoTarget = -1;
    } else if (cmd == "A") {
        _demoJog = 0;
        _demoTarget = -1;
    }
}

void RotatorController::DemoTick() {
    const double step = kDemoDegreesPerSecond * kDemoTickMs / 1000.0;
    if (_demoJog != 0) {
        _demoAzimuth += _demoJog * step;
    } else if (_demoTarget >= 0) {
        double diff = std::fmod(_demoTarget - _demoAzimuth + 540.0, 360.0) - 180.0;   // shortest way round, -180..180
        if (std::fabs(diff) <= step) {
            _demoAzimuth = _demoTarget;
            _demoTarget = -1;
        } else {
            _demoAzimuth += diff > 0 ? step : -step;
        }
    } else {
        return;
    }
    _demoAzimuth = std::fmod(_demoAzimuth + 360.0, 360.0);
    DemoPublish(false);
}

void RotatorController::DemoPublish(bool force) {
    const int whole = static_cast<int>(std::lround(_demoAzimuth)) % 360;
    if (!force && whole == _demoShown) return;
    _demoShown = whole;
    HandleHeading(whole);
}

void RotatorController::Send(const std::string& bytes) {
    if (bytes.empty()) return;
    const QByteArray data = QByteArray::fromStdString(bytes);
    if (_demo) {
        DemoCommand(QString::fromUtf8(data).trimmed());   // the demo is a GS-232 whatever kind is chosen
        return;
    }
    if (_port && _port->isOpen()) _port->write(data);
    else if (_tcp && _tcp->state() == QAbstractSocket::ConnectedState) _tcp->write(data);
    else if (_udp) _udp->writeDatagram(data, QHostAddress(_udpHost), static_cast<quint16>(_udpPort));
}

bool RotatorController::GoToAzimuth(int degrees) {
    const int antenna = std::clamp(degrees, 0, 359);
    const auto command = _calibration.Command(antenna);
    if (!command) return false;
    _targetAzimuthDeg = antenna;
    _jog = 0;
    Send(RotatorMoveCommand(_demo ? RotatorProtocol::Gs232 : _protocol, *command));
    return true;
}

void RotatorController::Jog(bool on, bool clockwise) {
    if (!on) {
        Stop();
        return;
    }
    // Already at (or past) that end: do not start.
    if (_azimuthKnown && _calibration.Limited() && (clockwise ? _rotatorDeg >= _calibration.maxDeg : _rotatorDeg <= _calibration.minDeg)) return;
    _jog = clockwise ? 1 : -1;
    const RotatorProtocol protocol = _demo ? RotatorProtocol::Gs232 : _protocol;
    std::string command = RotatorJogCommand(protocol, clockwise);
    if (command.empty()) command = RotatorMoveCommand(protocol, clockwise ? _calibration.maxDeg : _calibration.minDeg);
    Send(command);
}

void RotatorController::RotateClockwise(bool on) { Jog(on, true); }
void RotatorController::RotateCounterClockwise(bool on) { Jog(on, false); }
void RotatorController::Stop() {
    _jog = 0;
    Send(RotatorStopCommand(_demo ? RotatorProtocol::Gs232 : _protocol));
}

} // namespace hl2::hardware
