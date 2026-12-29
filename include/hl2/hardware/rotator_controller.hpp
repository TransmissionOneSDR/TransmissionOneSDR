#pragma once

#include <memory>

#include <QByteArray>
#include <QObject>
#include <QString>

#include "hl2/hardware/rotator_status.hpp"
#include "hl2/hardware/rotator_protocol.hpp"

class QSerialPort;
class QTcpSocket;
class QUdpSocket;
class QTimer;

// Antenna rotator control, 2026-09-28 (user: "next up is a floating
// window for an antenna rotator", protocol/UI picked from suggestions:
// GS-232B, both a compass dial and a numeric readout, independently
// toggleable). Yaesu GS-232B, spoken over a plain serial port - same
// "QSerialPort + poll timer + exponential-backoff reconnect" architecture
// as JumaController (see its own header/.cpp remarks, this class mirrors
// it closely) rather than a shared base class, this project's own
// established "small self-contained duplication over a shared abstraction
// for two genuinely separate hardware controllers" convention.
//
// Real GS-232B command set (see RotatorLineParser's own header remarks
// for the azimuth-REPLY framing caveat - this class's own OUTGOING
// commands below are the well-documented, stable half of the protocol,
// not the part with real-world variance):
//   C\r   - query azimuth (reply parsed by RotatorLineParser)
//   Mddd\r - move to azimuth ddd (3-digit, 000-359)
//   R\r   - start rotating clockwise
//   L\r   - start rotating counter-clockwise
//   A\r   - stop rotation (also the correct command after R/L to halt a
//           jog, not a separate "stop" command - matches the real
//           GS-232B command set, no dedicated S command needed here)
namespace hl2::hardware {

class RotatorController : public QObject {
    Q_OBJECT

public:
    /// Real GS-232B factory default baud - some later units/third-party
    /// emulators default to 9600 instead, hence this app's own baud combo
    /// (RotatorWindow) rather than assuming this unconditionally.
    static constexpr int DefaultBaud = 4800;

    explicit RotatorController(QObject* parent = nullptr);
    ~RotatorController() override;

    RotatorController(const RotatorController&) = delete;
    RotatorController& operator=(const RotatorController&) = delete;

    /// Opens portName (e.g. "COM7") at 8N1 with the given baud, then
    /// starts a 1s azimuth poll (rotators move on the order of a few
    /// degrees per second, unlike JumaController's own faster power/SWR
    /// telemetry - no need to poll anywhere near as often).
    /// For the network kinds (SetProtocol) portName is "address" or "address:port", and the baud is not used.
    void Connect(const QString& portName, int baud = DefaultBaud);

    /// The kind of controller (GS-232 unless set). Changing it disconnects.
    void SetProtocol(RotatorProtocol protocol);
    [[nodiscard]] RotatorProtocol Protocol() const { return _protocol; }

    /// Antenna offset and end limits. Every heading this class takes or reports is where the antenna points.
    void SetCalibration(const RotatorCalibration& calibration);
    [[nodiscard]] const RotatorCalibration& Calibration() const { return _calibration; }

    /// Manual disconnect - suppresses auto-reconnect, same convention as
    /// JumaController::Disconnect.
    void Disconnect();

    /// Demo mode (2026-10-09): a simulated rotator with no hardware at all, for trying the panel out or showing it off. The controller
    /// answers its own GS-232B commands: it starts pointing at 225 degrees and turns toward a commanded azimuth (by the short way round)
    /// or while a jog button is held, at about 6 degrees a second. Disconnect() ends it.
    void StartDemo();
    [[nodiscard]] bool IsDemo() const { return _demo; }

    [[nodiscard]] bool IsConnected() const { return _connected; }
    [[nodiscard]] RotatorStatus Current() const;
    /// Last azimuth actually COMMANDED via GoToAzimuth - RotatorDialWidget's
    /// own target marker reads this, distinct from Current() (where the
    /// antenna actually is right now).
    [[nodiscard]] int TargetAzimuthDeg() const { return _targetAzimuthDeg; }

    /// Clamped to 0-359 before sending - an out-of-range value here would
    /// be a real bug (this app's own spinbox already clamps, but this is
    /// the boundary a hand-wired MIDI/Loupedeck mapping could still reach
    /// with an unclamped value in the future, matching JumaController::
    /// SetBand/SetGain's own defensive-clamp precedent).
    /// False, and nothing sent, when the end limits do not allow that heading.
    bool GoToAzimuth(int degrees);
    /// `on` starts rotating (R), `!on` stops (A) - designed for a
    /// press-and-hold jog button's own pressed/released signals
    /// (RotatorWindow), same UX convention this app's dictate-note button
    /// already uses (LogbookWindow's own _dictateButton).
    void RotateClockwise(bool on);
    void RotateCounterClockwise(bool on);
    /// Explicit stop - same A command RotateClockwise/CounterClockwise(false)
    /// sends, exposed directly for a dedicated Stop button (an operator
    /// should always have an unambiguous, always-available way to halt
    /// rotation regardless of which jog direction, if any, is mid-press).
    void Stop();

signals:
    void statusUpdated();
    void connectionStateChanged(bool connected);

private:
    void Send(const std::string& bytes);   // a whole command, terminator included
    void Jog(bool on, bool clockwise);
    void OpenNetwork(const QString& address);
    void ReadReplies();                    // splits _rxBuffer into lines
    void HandleHeading(int rotatorDeg);
    void SetConnected(bool connected);
    void ScheduleReconnect();
    void HandleUnexpectedDisconnect();
    void TeardownPort();
    void StartPoll();
    void DemoCommand(const QString& cmd);
    void DemoTick();
    void DemoPublish(bool force);

    std::unique_ptr<QSerialPort> _port;
    QTimer* _pollTimer = nullptr;
    QTimer* _reconnectTimer = nullptr;
    RotatorProtocol _protocol = RotatorProtocol::Gs232;
    RotatorCalibration _calibration;
    bool _azimuthKnown = false;
    int _rotatorDeg = 0;   // the rotator's own reading
    int _jog = 0;          // +1 clockwise, -1 counter-clockwise, 0 not jogging
    std::unique_ptr<QTcpSocket> _tcp;
    std::unique_ptr<QUdpSocket> _udp;
    QString _udpHost;
    int _udpPort = 12000;
    int _unanswered = 0;   // UDP has no connection to drop: questions asked since the last answer
    QString _lastPortName;
    int _lastBaud = DefaultBaud;
    bool _connected = false;
    bool _manualDisconnect = false;
    int _reconnectAttempts = 0;
    int _targetAzimuthDeg = 0;

    bool _demo = false;
    QTimer* _demoTimer = nullptr;
    double _demoAzimuth = 225.0;
    int _demoTarget = -1;   // -1: not heading anywhere
    int _demoJog = 0;       // +1 clockwise, -1 counter-clockwise, 0 none
    int _demoShown = -1;    // the whole degree last reported

    // Accumulates bytes between readyRead events, same reasoning as
    // JumaController::_rxBuffer - a reply isn't guaranteed to arrive in
    // one read. GS-232B's own terminator is a single "\r".
    QByteArray _rxBuffer;
};

} // namespace hl2::hardware
