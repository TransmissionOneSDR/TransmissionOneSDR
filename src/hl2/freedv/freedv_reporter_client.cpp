#include "hl2/freedv/freedv_reporter_client.hpp"

#include <QAbstractSocket>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>
#include <QWebSocket>

#include <algorithm>
#include <utility>

namespace hl2::freedv {

namespace {
// Real socket.io v4 defaults (pingInterval/pingTimeout) used as a fallback
// if the server's own "0" open packet is somehow missing them - matches
// SocketIoClient's own DEFAULT_PING_TIMER_INTERVAL_MS ballpark.
constexpr int kFallbackPingWatchdogMs = 45000;

// A frequency from the server (JSON number, so a double). Converting a negative, NaN or huge double to uint64_t is undefined behaviour,
// and a buggy or hostile server can send any of those, so anything that is not a plausible frequency becomes 0 ("unknown").
uint64_t HzFromJson(double value) {
    if (!(value >= 0.0 && value < 1.0e13)) return 0;
    return static_cast<uint64_t>(value);
}
} // namespace

FreeDvReporterClient::FreeDvReporterClient(QObject* parent) : QObject(parent) {
    _socket = std::make_unique<QWebSocket>();
    // The server is on the internet and its address can be changed: never buffer more than this from it (the largest real message is the
    // station list sent on connecting).
    _socket->setMaxAllowedIncomingMessageSize(4 * 1024 * 1024);
    _socket->setMaxAllowedIncomingFrameSize(4 * 1024 * 1024);
    connect(_socket.get(), &QWebSocket::connected, this, &FreeDvReporterClient::OnSocketConnected);
    connect(_socket.get(), &QWebSocket::disconnected, this, &FreeDvReporterClient::OnSocketDisconnected);
    connect(_socket.get(), &QWebSocket::textMessageReceived, this, &FreeDvReporterClient::OnTextMessageReceived);

    _pingWatchdog = new QTimer(this);
    _pingWatchdog->setSingleShot(true);
    connect(_pingWatchdog, &QTimer::timeout, this, &FreeDvReporterClient::OnPingTimeout);

    _retryTimer = new QTimer(this);
    _retryTimer->setSingleShot(true);
    connect(_retryTimer, &QTimer::timeout, this, &FreeDvReporterClient::Open);
    // A failed attempt never reaches "connected", so without this nothing would report or retry it.
    connect(_socket.get(), &QWebSocket::errorOccurred, this, [this] { ScheduleRetry(_socket->errorString()); });
}

FreeDvReporterClient::~FreeDvReporterClient() {
    Disconnect();
}

void FreeDvReporterClient::Connect(const QString& hostname, const QString& callsign, const QString& gridSquare,
                                    const QString& softwareVersion, bool reportOwnActivity,
                                    bool useSecureConnection) {
    Disconnect();

    _callsign = callsign;
    _gridSquare = gridSquare;
    _softwareVersion = softwareVersion;
    _reportOwnActivity = reportOwnActivity;
    const QString host = hostname.isEmpty() ? QString(kDefaultHostname) : hostname;
    const QString scheme = useSecureConnection ? "wss" : "ws";
    _url = QString("%1://%2/socket.io/?EIO=4&transport=websocket").arg(scheme, host);
    _wanted = true;
    _retrySeconds = 5;
    Open();
}

void FreeDvReporterClient::Open() {
    Drop();
    _retryTimer->stop();   // after Drop: closing an old socket must not queue a retry over this attempt
    _stations.clear();     // the server sends the whole list again
    _pingWatchdog->start(kFallbackPingWatchdogMs);   // an attempt that hangs is given up too
    _socket->open(QUrl(_url));
}

void FreeDvReporterClient::Disconnect() {
    _wanted = false;
    _retryTimer->stop();
    Drop();
}

void FreeDvReporterClient::Drop() {
    _pingWatchdog->stop();
    if (_socket->state() != QAbstractSocket::UnconnectedState) {
        const bool wanted = std::exchange(_wanted, false);   // closing it ourselves must not count as a failure
        _socket->abort();
        _wanted = wanted;
    }
    const bool wasConnected = _fullyConnected;
    _fullyConnected = false;
    if (wasConnected) emit connectionStateChanged(false);
}

void FreeDvReporterClient::OnSocketConnected() {
    SendEngineIoConnect();
}

void FreeDvReporterClient::OnSocketDisconnected() {
    _pingWatchdog->stop();
    const bool wasConnected = _fullyConnected;
    _fullyConnected = false;
    if (wasConnected) emit connectionStateChanged(false);
    ScheduleRetry("the connection closed");
}

void FreeDvReporterClient::ScheduleRetry(const QString& reason) {
    if (!_wanted || _retryTimer->isActive()) return;
    _pingWatchdog->stop();
    const int seconds = _retrySeconds;
    _retrySeconds = std::min(_retrySeconds * 2, 60);
    _retryTimer->start(seconds * 1000);
    // Before the reason goes out, so "disconnected" cannot replace it on screen.
    if (std::exchange(_fullyConnected, false)) emit connectionStateChanged(false);
    emit connectionFailed(reason, seconds);
}

void FreeDvReporterClient::OnPingTimeout() {
    // No ping from the server in time - treat the connection as dead,
    // matching the reference client's own pingTimer_ watchdog behavior
    // (SocketIoClient.cpp).
    Drop();
    ScheduleRetry("the server stopped answering");
}

void FreeDvReporterClient::SendEngineIoConnect() {
    QJsonObject auth;
    const bool canReport = _reportOwnActivity && !_callsign.isEmpty() && !_gridSquare.isEmpty();
    if (!canReport) {
        auth["role"] = "view";
    } else {
        auth["role"] = "report";
        auth["callsign"] = _callsign;
        auth["grid_square"] = _gridSquare;
        auth["version"] = _softwareVersion;
        auth["rx_only"] = false;
        auth["os"] = QSysInfo::prettyProductName();
    }
    auth["protocol_version"] = 2;

    const QString payload = "40" + QString::fromUtf8(QJsonDocument(auth).toJson(QJsonDocument::Compact));
    _socket->sendTextMessage(payload);
}

void FreeDvReporterClient::EmitEvent(const QString& eventName, const QJsonObject& params) {
    if (_socket->state() != QAbstractSocket::ConnectedState) return;

    QJsonArray arr;
    arr.append(eventName);
    arr.append(params);
    const QString payload = "42" + QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    _socket->sendTextMessage(payload);
}

void FreeDvReporterClient::ReportFrequency(uint64_t frequencyHz) {
    _lastFrequencyHz = frequencyHz;
    if (!_fullyConnected || !_reportOwnActivity) return;

    QJsonObject obj;
    // Safe as a double up to 2^53 Hz - never realistic for an HF/VHF radio
    // frequency (matches the reference client's own uint64_t "freq" field;
    // QJsonValue has no native 64-bit integer variant).
    obj["freq"] = static_cast<double>(frequencyHz);
    EmitEvent("freq_change", obj);
}

void FreeDvReporterClient::ReportTransmit(const QString& mode, bool transmitting) {
    _lastMode = mode;
    _lastTx = transmitting;
    if (!_fullyConnected || !_reportOwnActivity) return;

    QJsonObject obj;
    obj["mode"] = mode;
    obj["transmitting"] = transmitting;
    EmitEvent("tx_report", obj);
}

void FreeDvReporterClient::ResendCurrentState() {
    // Re-push whatever we last knew locally, same "reconnect shouldn't show
    // as 'unknown' to everyone else" reasoning as the reference client's own
    // onFreeDVReporterConnectionSuccessful_.
    if (!_reportOwnActivity) return;

    if (_lastFrequencyHz != 0) {
        QJsonObject freqObj;
        freqObj["freq"] = static_cast<double>(_lastFrequencyHz);
        EmitEvent("freq_change", freqObj);
    }

    QJsonObject txObj;
    txObj["mode"] = _lastMode;
    txObj["transmitting"] = _lastTx;
    EmitEvent("tx_report", txObj);
}

void FreeDvReporterClient::OnTextMessageReceived(const QString& message) {
    if (!message.isEmpty()) HandleEngineIoPacket(message);
}

void FreeDvReporterClient::HandleEngineIoPacket(const QString& packet) {
    const QChar type = packet.at(0);
    const QString rest = packet.mid(1);

    switch (type.toLatin1()) {
        case '0': { // open - handshake, carries pingInterval/pingTimeout
            const QJsonObject obj = QJsonDocument::fromJson(rest.toUtf8()).object();
            const int pingInterval = obj.value("pingInterval").toInt(25000);
            const int pingTimeout = obj.value("pingTimeout").toInt(20000);
            const int watchdogMs = (pingInterval > 0 && pingTimeout > 0) ? (pingInterval + pingTimeout) : kFallbackPingWatchdogMs;
            _pingWatchdog->start(watchdogMs);
            break;
        }
        case '1': // close - server is ending the session
            Drop();
            ScheduleRetry("the server ended the session");
            break;
        case '2': // ping from server - reply with a raw pong, reset the watchdog
            _socket->sendTextMessage("3");
            _pingWatchdog->start(_pingWatchdog->interval());
            break;
        case '4': // message - hand off to the Socket.IO layer
            HandleSocketIoPacket(rest);
            break;
        default:
            // Transport-upgrade-related packet types this app never uses
            // (this client always connects with transport=websocket
            // directly, no long-polling handshake to upgrade from).
            break;
    }
}

void FreeDvReporterClient::HandleSocketIoPacket(const QString& packet) {
    if (packet.isEmpty()) return;

    const QChar type = packet.at(0);
    const QString rest = packet.mid(1);

    switch (type.toLatin1()) {
        case '0': // namespace-connect ack - the real signal to wait for is
                  // our own "connection_successful" app-level event below,
                  // same distinction the reference client's own
                  // isFullyConnected_ makes.
            break;
        case '2': { // event: [name, args]
            const QJsonDocument doc = QJsonDocument::fromJson(rest.toUtf8());
            if (!doc.isArray()) break;
            const QJsonArray arr = doc.array();
            if (arr.isEmpty() || !arr.at(0).isString()) break;
            HandleServerEvent(arr.at(0).toString(), arr.size() > 1 ? arr.at(1) : QJsonValue());
            break;
        }
        case '4': // namespace-connect error
            Drop();
            ScheduleRetry("the server refused the connection");
            break;
        default:
            break;
    }
}

void FreeDvReporterClient::HandleServerEvent(const QString& eventName, const QJsonValue& args) {
    if (eventName == "connection_successful") {
        _fullyConnected = true;
        _retrySeconds = 5;
        _retryTimer->stop();
        emit connectionStateChanged(true);
        ResendCurrentState();
        return;
    }

    if (eventName == "bulk_update") {
        // The initial full-table dump - an array of [name, args] pairs
        // replayed through this exact same handler.
        if (!args.isArray()) return;
        for (const QJsonValue& entry : args.toArray()) {
            if (!entry.isArray()) continue;
            const QJsonArray pair = entry.toArray();
            if (pair.isEmpty() || !pair.at(0).isString()) continue;
            HandleServerEvent(pair.at(0).toString(), pair.size() > 1 ? pair.at(1) : QJsonValue());
        }
        return;
    }

    if (eventName == "qsy_request") {
        if (!args.isObject()) return;
        const QJsonObject obj = args.toObject();
        emit qsyRequestReceived(obj.value("callsign").toString(),
                                 HzFromJson(obj.value("frequency").toDouble()), obj.value("message").toString());
        return;
    }

    if (!args.isObject()) return;
    const QJsonObject obj = args.toObject();
    const QString sid = obj.value("sid").toString();
    if (sid.isEmpty()) return;

    // Merge into the running per-sid record - each of these events only
    // carries part of the picture (see this class's own header remarks).
    if (sid.size() > 64 || (!_stations.contains(sid) && _stations.size() >= 5000)) return;   // far more than are ever really online
    FreeDvReporterStation& station = _stations[sid];
    station.sid = sid;
    if (obj.contains("callsign")) station.callsign = obj.value("callsign").toString().left(32);
    if (obj.contains("grid_square")) station.gridSquare = obj.value("grid_square").toString().left(16);
    if (obj.contains("rx_only")) station.rxOnly = obj.value("rx_only").toBool();

    if (eventName == "new_connection") {
        // Nothing further beyond the common fields just merged above.
    } else if (eventName == "remove_connection") {
        _stations.remove(sid);
        emit stationRemoved(sid);
        return;
    } else if (eventName == "freq_change") {
        if (obj.contains("freq")) station.frequencyHz = HzFromJson(obj.value("freq").toDouble());
    } else if (eventName == "tx_report") {
        if (obj.contains("mode")) station.mode = obj.value("mode").toString();
        if (obj.contains("transmitting")) station.transmitting = obj.value("transmitting").toBool();
    } else {
        // rx_report/message_update - not surfaced in this app yet (see
        // this class's own header remarks).
        return;
    }

    emit stationUpdated(station);
}

} // namespace hl2::freedv
