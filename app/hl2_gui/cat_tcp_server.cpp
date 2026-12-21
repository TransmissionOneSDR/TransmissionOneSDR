#include "cat_tcp_server.hpp"

#include <QHostAddress>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>

namespace hl2::gui {

namespace {
constexpr const char* kEnabledKey = "cat/tcp/enabled";
constexpr const char* kPortKey = "cat/tcp/port";
constexpr const char* kRigIdKey = "cat/tcp/rigId";
constexpr const char* kProtocolKey = "cat/tcp/protocol";
} // namespace

CatTcpConfig CatTcpConfig::Load() {
    QSettings s;
    CatTcpConfig c;
    c.enabled = s.value(kEnabledKey, c.enabled).toBool();
    c.tcpPort = static_cast<quint16>(s.value(kPortKey, c.tcpPort).toUInt());
    c.rigId = s.value(kRigIdKey, c.rigId).toInt();
    c.protocol = s.value(kProtocolKey, c.protocol).toInt();
    return c;
}

void CatTcpConfig::Save() const {
    QSettings s;
    s.setValue(kEnabledKey, enabled);
    s.setValue(kPortKey, tcpPort);
    s.setValue(kRigIdKey, rigId);
    s.setValue(kProtocolKey, protocol);
}

CatTcpServer::CatTcpServer(hl2::cat::ICatHost& host, QObject* parent) : QObject(parent), _parser(host, 19, kPortIndex), _rigctl(host, kPortIndex) {}

CatTcpServer::~CatTcpServer() { CloseClient(/*deferDelete=*/false); }

bool CatTcpServer::IsConnected() const { return _client != nullptr; }

void CatTcpServer::SetStatus(const QString& status) {
    if (status == _status) return;
    _status = status;
    emit StatusChanged(_status);
}

void CatTcpServer::CloseClient(bool deferDelete) {
    if (!_client) return;
    QTcpSocket* client = _client;
    _client = nullptr;
    client->disconnect(this);
    if (client->state() != QAbstractSocket::UnconnectedState) client->close();
    // CloseClient can run from inside the socket's own disconnected/errorOccurred signal, so it must outlive this call.
    if (deferDelete) client->deleteLater();
    else delete client;
}

void CatTcpServer::Apply(const CatTcpConfig& config) {
    const bool listenChanged = config.enabled != _config.enabled || config.tcpPort != _config.tcpPort || config.protocol != _config.protocol;
    _config = config;
    _parser.SetRigId(config.rigId);
    if (!listenChanged) return; // only the rig ID changed (or nothing did) - the running listener/connection can stay up

    if (_client) {
        CloseClient(/*deferDelete=*/true);
        emit PortClosed(kPortIndex);
    }
    _server.reset();
    _commandCount = 0;

    if (!config.enabled) {
        SetStatus("Off");
        return;
    }

    if (config.tcpPort == 0) {   // no port chosen yet - never let the OS pick a random one
        SetStatus("Type a TCP port number first");
        return;
    }
    _server = std::make_unique<QTcpServer>(this);
    connect(_server.get(), &QTcpServer::newConnection, this, &CatTcpServer::OnNewConnection);
    // Loopback only, by design - see this class's own header remarks: a CAT socket can key the transmitter, so it is
    // never exposed off this PC.
    if (!_server->listen(QHostAddress::LocalHost, config.tcpPort)) {
        SetStatus(QString("Cannot listen on 127.0.0.1:%1: %2").arg(config.tcpPort).arg(_server->errorString()));
        _server.reset();
        return;
    }
    SetStatus(QString("Listening on 127.0.0.1:%1").arg(config.tcpPort));
}

void CatTcpServer::OnNewConnection() {
    if (!_server) return;
    while (_server->hasPendingConnections()) {
        QTcpSocket* incoming = _server->nextPendingConnection();
        if (_client) {
            // One client at a time - refuse the second, exactly like a serial port that is already open.
            incoming->disconnectFromHost();
            incoming->deleteLater();
            continue;
        }
        _client = incoming;
        _commandCount = 0;
        _rigctl.Reset();
        connect(_client, &QTcpSocket::readyRead, this, &CatTcpServer::OnReadyRead);
        connect(_client, &QTcpSocket::disconnected, this, [this]() {
            if (!_client) return;
            CloseClient(/*deferDelete=*/true);
            SetStatus(QString("Listening on 127.0.0.1:%1").arg(_config.tcpPort));
            emit PortClosed(kPortIndex);
        });
        SetStatus(QString("Connected - %1:%2").arg(_client->peerAddress().toString()).arg(_client->peerPort()));
    }
}

void CatTcpServer::OnReadyRead() {
    if (!_client) return;
    const QByteArray bytes = _client->readAll();
    {
        QString shown;
        for (char ch : bytes) {
            const unsigned char c = static_cast<unsigned char>(ch);
            if (c == 0x0D) shown += QStringLiteral("\\r");
            else if (c == 0x0A) shown += QStringLiteral("\\n");
            else if (c < 0x20 || c > 0x7E) shown += QStringLiteral("\\x") + QString("%1").arg(c, 2, 16, QLatin1Char('0'));
            else shown += QChar(c);
        }
        emit Traffic(kPortIndex, true, shown);
    }
    const std::string_view view(bytes.constData(), static_cast<size_t>(bytes.size()));
    // The first bytes of a connection: a web browser is turned away before anything it sent is obeyed.
    if (_commandCount == 0 && hl2::cat::LooksLikeWebRequest(view)) {
        CloseClient(/*deferDelete=*/true);
        SetStatus(QString("Listening on 127.0.0.1:%1 (a web page's request was refused)").arg(_config.tcpPort));
        emit PortClosed(kPortIndex);
        return;
    }
    const bool hamlib = _config.protocol == 1;
    const auto replies = hamlib ? _rigctl.Feed(view) : _parser.Feed(view);
    for (const std::string& reply : replies) {
        _client->write(QByteArray::fromStdString(reply));
        QString shown = QString::fromStdString(reply);
        shown.replace('\n', QStringLiteral("\\n"));
        emit Traffic(kPortIndex, false, shown);
        _commandCount++;
    }
    if (hamlib && _rigctl.CloseRequested()) { // the client sent q: hang up after what it asked for was sent
        _client->flush();
        _client->disconnectFromHost();
    }
}

} // namespace hl2::gui
