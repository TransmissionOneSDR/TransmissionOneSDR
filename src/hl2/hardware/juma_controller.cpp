#include "hl2/hardware/juma_controller.hpp"

#include <algorithm>
#include <cmath>

#include <QSerialPort>
#include <QTimer>

namespace hl2::hardware {

namespace {
constexpr int kPollIntervalMs = 300;
} // namespace

JumaController::JumaController(QObject* parent) : QObject(parent) {
    _pollTimer = new QTimer(this);
    connect(_pollTimer, &QTimer::timeout, this, [this] { Send("=R"); });

    _reconnectTimer = new QTimer(this);
    _reconnectTimer->setSingleShot(true);
    connect(_reconnectTimer, &QTimer::timeout, this, [this] {
        if (!_manualDisconnect && !_lastPortName.isEmpty()) Connect(_lastPortName, _lastBaud);
    });
}

JumaController::~JumaController() {
    _manualDisconnect = true;
    TeardownPort();
}

void JumaController::TeardownPort() {
    _pollTimer->stop();
    if (_port) {
        _port->disconnect(this);
        _port->close();
        _port.reset();
    }
    _rxBuffer.clear();
}

void JumaController::Connect(const QString& portName, int baud) {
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
        // Split on EITHER \r or \n as a line separator - the real
        // terminator is "\n\r" (LF then CR, bench-confirmed reversed
        // from normal CRLF), but treating either byte alone as a
        // separator handles that ordering (and a stray \r\n from some
        // other source) equally safely without needing to special-case
        // the exact two-byte sequence.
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

    // Real warm-up sequence, absolute
    // timing: let the FTDI/amp buffer settle after port-open
    // (400ms) before the first poll, a second warm-up poll 150ms after
    // that, then start the recurring 300ms poll 150ms after THAT -
    // matches "first responses were garbled otherwise" per that class's
    // own comment.
    QTimer::singleShot(400, this, [this] {
        if (!_connected) return;
        Send("=R");
        QTimer::singleShot(150, this, [this] {
            if (!_connected) return;
            Send("=R");
            QTimer::singleShot(150, this, [this] {
                if (!_connected) return;
                StartPoll();
            });
        });
    });
}

void JumaController::StartPoll() {
    Send("=R");
    _pollTimer->start(kPollIntervalMs);
}

void JumaController::Disconnect() {
    _manualDisconnect = true;
    _reconnectTimer->stop();
    TeardownPort();
    if (_connected) {
        _connected = false;
        emit connectionStateChanged(false);
    }
}

void JumaController::HandleUnexpectedDisconnect() {
    if (!_connected) return;
    // This runs from the port's own errorOccurred signal (cable pulled, driver reset). Deleting the QSerialPort right here would destroy the
    // object that is still in the middle of emitting - undefined behaviour and a likely crash - so it is closed now and deleted afterwards.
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

void JumaController::ScheduleReconnect() {
    _reconnectAttempts++;
    // Real formula: 2^attempts seconds, capped at 30 -
    // 2, 4, 8, 16, 30, 30, 30...
    const double delaySec = std::min(30.0, std::pow(2.0, _reconnectAttempts));
    _reconnectTimer->start(static_cast<int>(delaySec * 1000.0));
}

void JumaController::Send(const QString& cmd) {
    if (_port && _port->isOpen()) _port->write((cmd + "\n\r").toUtf8());
}

bool JumaController::SetOperate(bool on) {
    if (on && ChangesBlocked()) return false;
    Send(on ? "=O" : "=S");
    return true;
}

bool JumaController::SetBand(int band) {
    if (ChangesBlocked()) return false;
    Send(QString("=B%1").arg(std::clamp(band, 1, 9)));
    return true;
}

bool JumaController::SetGain(int gain) {
    if (ChangesBlocked()) return false;
    Send(QString("=G%1").arg(std::clamp(gain, 1, 4)));
    return true;
}

void JumaController::ClearAlarms() { Send("=C"); }

} // namespace hl2::hardware
