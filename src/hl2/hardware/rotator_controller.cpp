#include "hl2/hardware/rotator_controller.hpp"

#include <algorithm>
#include <cmath>

#include <QSerialPort>
#include <QTimer>

namespace hl2::hardware {

namespace {
constexpr int kPollIntervalMs = 1000;
constexpr int kDemoTickMs = 100;
constexpr double kDemoDegreesPerSecond = 6.0;
} // namespace

RotatorController::RotatorController(QObject* parent) : QObject(parent) {
    _pollTimer = new QTimer(this);
    connect(_pollTimer, &QTimer::timeout, this, [this] { Send("C"); });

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
    _rxBuffer.clear();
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
        // Real GS-232B terminator is a single "\r" - treating either \r
        // or \n as a separator (same as JumaController's own framing)
        // costs nothing and tolerates a stray \n some emulators add.
        for (;;) {
            int sepIndex = -1;
            for (int i = 0; i < _rxBuffer.size(); i++) {
                if (_rxBuffer[i] == '\n' || _rxBuffer[i] == '\r') {
                    sepIndex = i;
                    break;
                }
            }
            if (sepIndex < 0) break;
            const QByteArray line = _rxBuffer.left(sepIndex);
            _rxBuffer.remove(0, sepIndex + 1);
            if (line.isEmpty()) continue;
            if (_parser.ParseLine(line.toStdString())) emit statusUpdated();
        }
        if (_rxBuffer.size() > 4096) _rxBuffer.clear();   // a device that never sends a line end must not grow this without bound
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
    Send("C");
    _pollTimer->start(kPollIntervalMs);
}

void RotatorController::Disconnect() {
    _manualDisconnect = true;
    _reconnectTimer->stop();
    _demo = false;
    _demoTimer->stop();
    TeardownPort();
    if (_connected) {
        _connected = false;
        emit connectionStateChanged(false);
    }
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
    _targetAzimuthDeg = 225;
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
    if (_parser.ParseLine(QString("+%1").arg(whole, 4, 10, QChar('0')).toStdString())) emit statusUpdated();
}

void RotatorController::Send(const QString& cmd) {
    if (_demo) {
        DemoCommand(cmd);
        return;
    }
    if (_port && _port->isOpen()) _port->write((cmd + "\r").toUtf8());
}

void RotatorController::GoToAzimuth(int degrees) {
    int clamped = std::clamp(degrees, 0, 359);
    _targetAzimuthDeg = clamped;
    Send(QString("M%1").arg(clamped, 3, 10, QChar('0')));
}

void RotatorController::RotateClockwise(bool on) { Send(on ? "R" : "A"); }
void RotatorController::RotateCounterClockwise(bool on) { Send(on ? "L" : "A"); }
void RotatorController::Stop() { Send("A"); }

} // namespace hl2::hardware
