#include "cat_serial_port.hpp"

#include <QSerialPort>
#include <QSettings>
#include <QTimer>

#include <algorithm>

namespace hl2::gui {

namespace {
QString Key(int index, const char* name) { return QString("cat/port%1/%2").arg(index + 1).arg(name); }
constexpr int kRetryMs = 3000;
} // namespace

CatPortConfig CatPortConfig::Load(int index) {
    QSettings s;
    CatPortConfig c;
    c.enabled = s.value(Key(index, "enabled"), c.enabled).toBool();
    c.portName = s.value(Key(index, "portName"), c.portName).toString();
    c.baud = s.value(Key(index, "baud"), c.baud).toInt();
    c.dataBits = s.value(Key(index, "dataBits"), c.dataBits).toInt();
    c.parity = s.value(Key(index, "parity"), c.parity).toInt();
    c.stopBits = s.value(Key(index, "stopBits"), c.stopBits).toInt();
    c.flowControl = s.value(Key(index, "flowControl"), c.flowControl).toInt();
    c.rigId = s.value(Key(index, "rigId"), c.rigId).toInt();
    c.Sanitize();
    return c;
}

void CatPortConfig::Save(int index) const {
    QSettings s;
    s.setValue(Key(index, "enabled"), enabled);
    s.setValue(Key(index, "portName"), portName);
    s.setValue(Key(index, "baud"), baud);
    s.setValue(Key(index, "dataBits"), dataBits);
    s.setValue(Key(index, "parity"), parity);
    s.setValue(Key(index, "stopBits"), stopBits);
    s.setValue(Key(index, "flowControl"), flowControl);
    s.setValue(Key(index, "rigId"), rigId);
}

QString CatPortConfig::FramingText() const {
    const char parityChar = parity == 1 ? 'E' : parity == 2 ? 'O' : 'N';
    return QString("%1 %2%3%4").arg(baud).arg(dataBits).arg(parityChar).arg(stopBits);
}

CatSerialPort::CatSerialPort(int index, hl2::cat::ICatHost& host, QObject* parent)
    : QObject(parent), _index(index), _parser(host, 19, index) {
    _retryTimer = new QTimer(this);
    _retryTimer->setInterval(kRetryMs);
    connect(_retryTimer, &QTimer::timeout, this, &CatSerialPort::TryOpen);
}

CatSerialPort::~CatSerialPort() { Close(/*deferDelete=*/false); }

bool CatSerialPort::IsOpen() const { return _port && _port->isOpen(); }

void CatSerialPort::SetStatus(const QString& status) {
    if (status == _status) return;
    _status = status;
    emit StatusChanged(_index, _status);
}

void CatSerialPort::Close(bool deferDelete) {
    _retryTimer->stop();
    if (_port) {
        const bool wasOpen = _port->isOpen();
        _port->disconnect(this);
        if (wasOpen) _port->close();
        // Close() can run from inside this port's own errorOccurred signal, so the object must outlive that call.
        if (deferDelete) _port.release()->deleteLater();
        else _port.reset();
        if (wasOpen && deferDelete) emit PortClosed(_index); // not from the destructor
    }
}

void CatSerialPort::Apply(const CatPortConfig& config) {
    _config = config;
    _parser.SetRigId(config.rigId);
    Close();
    _commandCount = 0;
    if (!config.enabled) {
        SetStatus("Off");
        return;
    }
    if (config.portName.isEmpty()) {
        SetStatus("Choose a COM port");
        return;
    }
    TryOpen();
}

void CatSerialPort::TryOpen() {
    if (IsOpen()) return;
    if (!_config.enabled || _config.portName.isEmpty()) return;
    _port = std::make_unique<QSerialPort>(_config.portName);
    _port->setBaudRate(_config.baud);
    _port->setDataBits(_config.dataBits == 7 ? QSerialPort::Data7 : QSerialPort::Data8);
    _port->setParity(_config.parity == 1 ? QSerialPort::EvenParity
                                         : _config.parity == 2 ? QSerialPort::OddParity : QSerialPort::NoParity);
    _port->setStopBits(_config.stopBits == 2 ? QSerialPort::TwoStop : QSerialPort::OneStop);
    _port->setFlowControl(_config.flowControl == 1 ? QSerialPort::HardwareControl
                                                   : _config.flowControl == 2 ? QSerialPort::SoftwareControl
                                                                              : QSerialPort::NoFlowControl);
    if (!_port->open(QIODevice::ReadWrite)) {
        SetStatus(QString("Cannot open %1: %2 - retrying").arg(_config.portName, _port->errorString()));
        _port.reset();
        _retryTimer->start();
        return;
    }
    _retryTimer->stop();
    connect(_port.get(), &QSerialPort::readyRead, this, &CatSerialPort::OnReadyRead);
    connect(_port.get(), &QSerialPort::errorOccurred, this, &CatSerialPort::OnError);
    SetStatus(QString("Open - %1 %2").arg(_config.portName, _config.FramingText()));
}

void CatSerialPort::OnReadyRead() {
    if (!_port) return;
    const QByteArray bytes = _port->readAll();
    {
        // Printable form for the traffic monitor (CR/LF and control bytes shown as escapes).
        QString shown;
        for (char ch : bytes) {
            const unsigned char c = static_cast<unsigned char>(ch);
            if (c == 0x0D) shown += QStringLiteral("\\r");
            else if (c == 0x0A) shown += QStringLiteral("\\n");
            else if (c < 0x20 || c > 0x7E) shown += QStringLiteral("\\x") + QString("%1").arg(c, 2, 16, QLatin1Char('0'));
            else shown += QChar(c);
        }
        emit Traffic(_index, true, shown);
    }
    const auto replies = _parser.Feed(std::string_view(bytes.constData(), static_cast<size_t>(bytes.size())));
    for (const std::string& reply : replies) {
        _port->write(QByteArray::fromStdString(reply));
        emit Traffic(_index, false, QString::fromStdString(reply));
        _commandCount++;
    }
}

void CatSerialPort::OnError() {
    if (!_port) return;
    const auto error = _port->error();
    if (error == QSerialPort::NoError) return;
    // A vanished adapter (unplugged USB serial) or a fatal I/O error: drop the port and go back to retrying, so it
    // reconnects by itself when the device returns.
    if (error == QSerialPort::ResourceError || error == QSerialPort::DeviceNotFoundError ||
        error == QSerialPort::PermissionError || error == QSerialPort::UnknownError) {
        const QString why = _port->errorString();
        Close();
        SetStatus(QString("%1 lost: %2 - retrying").arg(_config.portName, why));
        _retryTimer->start();
    }
}

} // namespace hl2::gui
