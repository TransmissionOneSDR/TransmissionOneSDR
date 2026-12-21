#pragma once

#include <functional>
#include <memory>

#include <QObject>
#include <QString>

#include "hl2/hardware/antenna_switch_message_parser.hpp"

class QWebSocket;
class QTimer;

// The real ESP32 protocol (plain WebSocket,
// ws://{ip}/ws, JSON text frames - see antenna_switch_message_parser.hpp
// for the message format) and this class's own method remarks for the
// exponential-backoff reconnect behavior.
namespace hl2::hardware {

class AntennaSwitchController : public QObject {
    Q_OBJECT

public:
    explicit AntennaSwitchController(QObject* parent = nullptr);
    ~AntennaSwitchController() override;

    AntennaSwitchController(const AntennaSwitchController&) = delete;
    AntennaSwitchController& operator=(const AntennaSwitchController&) = delete;

    /// Connects to ws://{ip}/ws. Safe to call again with a different ip
    /// while already connected/connecting - tears down any existing
    /// socket first.
    void Connect(const QString& ip);

    /// Manual disconnect - suppresses the auto-reconnect that would
    /// otherwise follow an unexpected close (see this class's own
    /// _manualDisconnect flag remarks).
    void Disconnect();

    [[nodiscard]] bool IsConnected() const { return _connected; }
    [[nodiscard]] const AntennaSwitchState& Current() const { return _parser.Current(); }

    /// RADIO SAFETY: while `blocked` returns true nothing that can move the switch is sent (SelectAntenna, SetAuto, SendBand), so
    /// the antenna is never changed under transmit power by this program. It cannot stop a switch that follows the band by itself.
    void SetChangeBlocker(std::function<bool()> blocked) { _changeBlocker = std::move(blocked); }
    [[nodiscard]] bool ChangesBlocked() const { return _changeBlocker && _changeBlocker(); }

    /// Selects antenna port `id` (0-based, matches the device's own
    /// indexing) - clamped to the real, currently-known port count
    /// (Current().States.size(), never empty - see AntennaSwitchState's
    /// own remarks) before being sent. Audit finding 2026-08-29: an
    /// out-of-range id from a MIDI mapping (the generic MIDI parameter
    /// spin box allows 0-99 for every parameterized command, with no
    /// per-command range awareness) reached this method with no
    /// validation at all, sending an undefined port-select command to
    /// the real switch over its WebSocket connection.
    /// False: refused because changes are blocked.
    bool SelectAntenna(int id);
    /// Switches the device between AUTO (band-follow) and MANUAL mode.
    bool SetAuto(bool val);   // false: refused because changes are blocked
    /// Pushes the radio's current band (1-10, hl2::hardware::FreqHzToBand's
    /// own scheme) so the device can auto-select an antenna in AUTO mode.
    /// Deduped internally against the last band actually sent - cheap to
    /// call on every UI tick regardless of whether the band changed.
    void SendBand(int band);

signals:
    void stateUpdated();
    void connectionStateChanged(bool connected);

private:
    void ScheduleReconnect();
    void Send(const QString& json);
    void TeardownSocket();

    std::function<bool()> _changeBlocker;
    std::unique_ptr<QWebSocket> _socket;
    QTimer* _reconnectTimer = nullptr;
    AntennaSwitchMessageParser _parser;
    QString _lastIp;
    bool _connected = false;
    bool _manualDisconnect = false;
    int _reconnectAttempts = 0;
    int _lastSentBand = 0;
};

} // namespace hl2::hardware
