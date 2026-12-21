#pragma once

#include <cstdint>
#include <memory>

#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QObject>
#include <QString>

class QWebSocket;
class QTimer;

// FreeDV Reporter (qso.freedv.org) - the live station-activity map/table the
// official FreeDV GUI reports to and reads from (callsign, grid square,
// frequency, mode, TX state). Real protocol confirmed directly from the
// FreeDV project's own shared client source (tmiw/freedv-backend,
// src/reporting/FreeDVReporter.{h,cpp} + src/util/SocketIoClient.{h,cpp}),
// not guessed: Engine.IO v4 packet framing over a plain WebSocket to
// ws(s)://<host>/socket.io/?EIO=4&transport=websocket - '0'=open (carries
// pingInterval/pingTimeout), '1'=close, '2'=ping from server (reply raw
// "3"), '4'=message (Socket.IO layer beneath that: '0'=namespace-connect
// ack, '2'=event "[name,args]", '4'=namespace-connect error). Namespace
// connect is the literal string "40" + the auth JSON object appended
// directly (not a separate emit); every other outbound message is "42" +
// JSON([eventName, paramsObj]).
//
// Auth payload (sent once, in that "40" namespace-connect): role ("view" if
// not reporting own activity or callsign/grid aren't set, else "report"),
// callsign, grid_square, version, rx_only, os, protocol_version (2) - "view"
// still receives every other station's live updates, it just never
// publishes this station's own. Outbound events once the server confirms
// "connection_successful": freq_change {freq}, tx_report
// {mode,transmitting}. Inbound events populate the live station table:
// new_connection/remove_connection/freq_change/tx_report (each sid-keyed,
// merged into one running per-station record - see .cpp remarks) and
// bulk_update (the initial full-table dump: an array of [name,args] pairs
// replayed through the same handlers). rx_report (who a station is
// currently hearing) and message_update are intentionally not surfaced -
// this app doesn't decode a remote callsign off the FreeDV audio yet.
//
// Deliberately does NOT act on an incoming qsy_request (a remote station on
// the network asking this one to retune) - same "nothing outside the user's
// own local input moves the radio" standing rule this project already
// applies to PTT/TUNE. The signal exists so the UI can show the request,
// never to silently retune.
namespace hl2::freedv {

struct FreeDvReporterStation {
    QString sid;
    QString callsign;
    QString gridSquare;
    uint64_t frequencyHz = 0;
    QString mode;
    bool transmitting = false;
    bool rxOnly = false;
};

class FreeDvReporterClient : public QObject {
    Q_OBJECT

public:
    static constexpr const char* kDefaultHostname = "qso.freedv.org";

    explicit FreeDvReporterClient(QObject* parent = nullptr);
    ~FreeDvReporterClient() override;

    FreeDvReporterClient(const FreeDvReporterClient&) = delete;
    FreeDvReporterClient& operator=(const FreeDvReporterClient&) = delete;

    /// reportOwnActivity=false connects with role "view" (the protocol's own
    /// built-in read-only mode) - still receives every other station's live
    /// updates, just never sends this station's own callsign/grid/
    /// frequency/mode. Safe to call again while already connected/
    /// connecting - tears down any existing socket first, same convention
    /// as Atr1000Controller::Connect.
    void Connect(const QString& hostname, const QString& callsign, const QString& gridSquare,
                 const QString& softwareVersion, bool reportOwnActivity, bool useSecureConnection = true);

    /// Manual disconnect. A connection that fails or drops on its own is
    /// retried (see connectionFailed) until this is called.
    void Disconnect();

    [[nodiscard]] bool IsConnected() const { return _fullyConnected; }

    /// No-ops (but still remembered, for ResendCurrentState after a
    /// reconnect) while not reporting own activity or not yet fully
    /// connected - safe to call unconditionally from VFO/TX state change
    /// handlers regardless of whether reporting is currently active.
    void ReportFrequency(uint64_t frequencyHz);
    void ReportTransmit(const QString& mode, bool transmitting);

signals:
    void connectionStateChanged(bool connected);
    /// The server could not be reached, or the connection was lost; another
    /// attempt follows in retrySeconds (5, doubling to 60).
    void connectionFailed(const QString& reason, int retrySeconds);
    /// Fires with the FULL merged record for a station (see .cpp remarks) -
    /// every field reflects the latest known value, not just what this
    /// particular server event carried.
    void stationUpdated(const hl2::freedv::FreeDvReporterStation& station);
    void stationRemoved(const QString& sid);
    /// callsign, frequencyHz, message - surfaced only, never acted on (see
    /// this class's own header remarks above).
    void qsyRequestReceived(const QString& callsign, uint64_t frequencyHz, const QString& message);

private slots:
    void OnSocketConnected();
    void OnSocketDisconnected();
    void OnTextMessageReceived(const QString& message);
    void OnPingTimeout();

private:
    void SendEngineIoConnect();
    void Open();                                 // (re)opens the socket to _url
    void Drop();                                 // closes the socket, keeping the wish to be connected
    void ScheduleRetry(const QString& reason);   // no-op while one is already waiting, or after Disconnect()
    void EmitEvent(const QString& eventName, const QJsonObject& params);
    void HandleEngineIoPacket(const QString& packet);
    void HandleSocketIoPacket(const QString& packet);
    void HandleServerEvent(const QString& eventName, const QJsonValue& args);
    void ResendCurrentState();

    std::unique_ptr<QWebSocket> _socket;
    QTimer* _pingWatchdog = nullptr;
    QTimer* _retryTimer = nullptr;
    QString _url;
    bool _wanted = false;      // between Connect() and Disconnect()
    int _retrySeconds = 5;

    QString _callsign;
    QString _gridSquare;
    QString _softwareVersion;
    bool _reportOwnActivity = false;
    bool _fullyConnected = false;

    uint64_t _lastFrequencyHz = 0;
    QString _lastMode;
    bool _lastTx = false;

    /// Per-sid running record, merged incrementally as new_connection/
    /// freq_change/tx_report each arrive with only part of the picture -
    /// stationUpdated() always emits the merged whole, so the UI table
    /// never needs its own merge logic.
    QMap<QString, FreeDvReporterStation> _stations;
};

} // namespace hl2::freedv
