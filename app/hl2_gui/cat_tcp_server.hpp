#pragma once

#include <QObject>
#include <QString>

#include <memory>

#include "hl2/cat/kenwood_cat.hpp"
#include "hl2/cat/rigctl.hpp"

class QTcpServer;
class QTcpSocket;

namespace hl2::gui {

/// Everything the user can set for the TCP CAT server (Settings > CAT). Persisted under cat/tcp/.
struct CatTcpConfig {
    bool enabled = false;
    quint16 tcpPort = 0;    // 0 = not chosen yet (fresh install): type a port (4533 is a common free one) before enabling
    int rigId = 19;         // what ID; reports: 19 TS-2000, 20 TS-480, 13 TS-50S, 900 SDR-1000
    int protocol = 0;       // 0 = Kenwood TS-2000 CAT, 1 = Hamlib rigctld ("NET rigctl", default port 4532)

    static CatTcpConfig Load();
    void Save() const;
    [[nodiscard]] bool operator==(const CatTcpConfig&) const = default;
};

/// A network CAT server - the same Kenwood TS-2000 command set as the three serial ports (hl2::cat::KenwoodCatParser),
/// for software that expects a TCP CAT socket instead of a virtual COM port (e.g. no com0com installed). Listens on
/// 127.0.0.1 ONLY - deliberately not exposed on the LAN or over Tailscale, unlike the phone remote server: this socket
/// can key the transmitter (through the same "Allow CAT PTT" gate every other CAT port uses), so it stays local-only
/// with no setting to widen that, at least until asked for. One client at a time, like a serial port: a second
/// connection attempt while one is active is refused (closed immediately, no reply) rather than sharing the port's
/// single KenwoodCatParser / gate identity between two peers. Uses CAT port index 3 (0..2 are the serial ports).
class CatTcpServer : public QObject {
    Q_OBJECT
public:
    explicit CatTcpServer(hl2::cat::ICatHost& host, QObject* parent = nullptr);
    ~CatTcpServer() override;

    /// Applies a new configuration: closes any connection and stops listening, then restarts if `config.enabled`.
    void Apply(const CatTcpConfig& config);

    [[nodiscard]] const CatTcpConfig& Config() const { return _config; }
    /// Human-readable state: "Off", "Listening on 127.0.0.1:4533", "Connected - <peer>", "Cannot listen: ...".
    [[nodiscard]] QString Status() const { return _status; }
    [[nodiscard]] bool IsConnected() const;
    /// Number of complete commands answered since the current client connected.
    [[nodiscard]] quint64 CommandCount() const { return _commandCount; }

signals:
    void StatusChanged(const QString& status);
    /// The connected client dropped (closed, errored, or the server was reconfigured). MainWindow ends any CAT
    /// transmission this port had started, same as a serial port's PortClosed.
    void PortClosed(int portIndex);
    /// One line of CAT traffic for the monitor in Settings: `received` = bytes from the client, else our reply.
    void Traffic(int portIndex, bool received, const QString& text);

private:
    void SetStatus(const QString& status);
    void OnNewConnection();
    void OnReadyRead();
    void CloseClient(bool deferDelete);

    static constexpr int kPortIndex = 3;

    hl2::cat::KenwoodCatParser _parser;
    hl2::cat::RigctlParser _rigctl;
    CatTcpConfig _config;
    std::unique_ptr<QTcpServer> _server;
    QTcpSocket* _client = nullptr; // owned by _server via QObject parenting; nulled out on disconnect
    QString _status = "Off";
    quint64 _commandCount = 0;
};

} // namespace hl2::gui
