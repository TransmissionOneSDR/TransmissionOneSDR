#pragma once

#include <functional>
#include <memory>

#include <QByteArray>
#include <QObject>
#include <QString>

#include "hl2/hardware/juma_line_parser.hpp"

class QSerialPort;
class QTimer;

// See JumaLineParser's
// own remarks for the real bench-confirmed serial protocol, and this
// class's own method remarks for the warm-up/poll/reconnect sequence
// ported alongside it (400ms/150ms/150ms warm-up sends, then a 300ms
// recurring poll for the life of the connection).
namespace hl2::hardware {

class JumaController : public QObject {
    Q_OBJECT

public:
    /// Real hardware default -
    /// user-selectable 9600/19200/38400 in this app's Settings UI.
    static constexpr int DefaultBaud = 19200;

    explicit JumaController(QObject* parent = nullptr);
    ~JumaController() override;

    JumaController(const JumaController&) = delete;
    JumaController& operator=(const JumaController&) = delete;

    /// Opens portName (e.g. "COM6") at 8N1 with the given baud, then
    /// runs the real warm-up sequence (see this method's own .cpp
    /// remarks) before starting the 300ms status poll.
    void Connect(const QString& portName, int baud = DefaultBaud);

    /// Manual disconnect - suppresses auto-reconnect, same convention
    /// as AntennaSwitchController::Disconnect.
    void Disconnect();

    [[nodiscard]] bool IsConnected() const { return _connected; }
    [[nodiscard]] const JumaStatus& Current() const { return _parser.Current(); }

    /// RADIO SAFETY: while `blocked` returns true, or the amplifier itself reports that it is transmitting, nothing that switches
    /// its RF path is sent: going into Operate, the band and the gain. Standby and Clear Alarms are always sent. Every way into the
    /// amplifier (its window, a HUD, the Touch Console, MIDI, a remote PC) goes through these methods.
    void SetChangeBlocker(std::function<bool()> blocked) { _changeBlocker = std::move(blocked); }
    [[nodiscard]] bool ChangesBlocked() const { return (_changeBlocker && _changeBlocker()) || (_connected && Current().Tx); }

    /// False: refused because changes are blocked (only going INTO Operate can be refused).
    bool SetOperate(bool on);
    /// band is clamped to 1-9 (160m..10m, the real range this app's own
    /// Amplifier window band buttons send - see JumaController.cpp's own
    /// remarks) before being sent - audit finding 2026-08-29: an
    /// out-of-range value from a MIDI mapping (the generic MIDI parameter
    /// spin box allows 0-99 for every parameterized command, with no
    /// per-command range awareness) reached this method with no
    /// validation anywhere in the call chain, sending an undefined
    /// "=B<n>" command straight to the real amplifier over serial.
    bool SetBand(int band);   // false: refused because changes are blocked
    /// gain is clamped to 1-4, the real range this app's own Amplifier
    /// window gain buttons send - same reasoning as SetBand above.
    bool SetGain(int gain);   // false: refused because changes are blocked
    void ClearAlarms();

signals:
    void statusUpdated();
    void connectionStateChanged(bool connected);

private:
    void Send(const QString& cmd); // appends the real "\n\r" terminator (LF then CR - deliberately reversed, bench-confirmed)
    void ScheduleReconnect();
    void HandleUnexpectedDisconnect();
    void TeardownPort();
    void StartPoll();

    std::function<bool()> _changeBlocker;
    std::unique_ptr<QSerialPort> _port;
    QTimer* _pollTimer = nullptr;
    QTimer* _reconnectTimer = nullptr;
    JumaLineParser _parser;
    QString _lastPortName;
    int _lastBaud = DefaultBaud;
    bool _connected = false;
    bool _manualDisconnect = false;
    int _reconnectAttempts = 0;

    // Accumulates bytes between readyRead events - a single status
    // frame isn't guaranteed to arrive in one read, and the terminator
    // is "\n\r" (either byte alone is treated as a line separator here,
    // handling both orderings safely - see the .cpp's own remarks).
    QByteArray _rxBuffer;
};

} // namespace hl2::hardware
