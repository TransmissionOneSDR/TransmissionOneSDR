#pragma once

#include <memory>

#include <QObject>
#include <QString>

#include "hl2/hardware/atr1000_message_parser.hpp"

class QWebSocket;
class QTimer;

// Real, confirmed WebSocket JSON API of the vendor's own ATR_Control.exe
// (Antuner ATR-1000 automatic antenna tuner's PC bridge app - Config/
// config.json's own "websocket_port": 60001, Config/Tuner.json's own
// single configured "ATR-1000" tuner). ws://127.0.0.1:60001, fixed/
// local-only - deliberately no user-configurable IP/port (unlike
// AntennaSwitchController's real remote ESP32) since this app's own setup
// only ever has exactly one tuner on the same machine - see
// atr1000_window.hpp/SettingsWindow::BuildAtr1000Tab's own remarks for why
// no generic multi-tuner discovery/config UI was built.
//
// ATR_Control.exe itself must already be running in the background for
// any of this to connect - it's the real bridge down to the tuner's own
// lower-level hardware protocol, which this class deliberately never
// touches (and never needs to). Not running is the expected, common
// "not connected yet" case this class must fail gracefully for, not a
// hardware fault - same reconnect-forever philosophy as
// AntennaSwitchController for its own ESP32 possibly being powered off.
//
// Message envelope, both directions (confirmed from ATR_Control.exe's own
// bundled index.html, handleServerMessage): every message is one JSON
// object, `{"cmd":"<name>"[,"params":{...}]}` outgoing,
// `{"cmd":"<name>","success":bool,"data":{...}}` incoming for a response
// to a request. The identical `{"cmd":...,"data":{...}}` shape (no
// "success" field) also arrives completely UNSOLICITED for push events -
// tuner_meter (live SWR/forward-power), quick_tune_state (tune-progress
// updates while a tune this app or some OTHER client started is running),
// tuner_relay/tuner_tune_mode/tuner_memory_status (not surfaced by this
// app - see this class's own header remarks in atr1000_window.hpp for why
// a minimal first version skips them). Atr1000MessageParser (see its own
// header remarks) is the pure decoder half; this class owns the actual
// QWebSocket transport and reconnect behavior - same exponential-backoff
// formula as AntennaSwitchController, copied rather than shared (this
// project's own established "small self-contained duplication over a
// shared abstraction for two genuinely separate hardware controllers"
// convention).
//
// Command family CORRECTED 2026-08-31 (same-session fix, after tracing the
// vendor's own index.html more carefully): this app's single-button Tune
// uses `quickTune`/`stopQuickTune`/`quick_tune_state` - the vendor UI's own
// single-frequency "tune now" flow, sent with NO params. The similarly-
// named `startOneKeyTune`/`stopOneKeyTune`/`one_key_tune_state` family is a
// DIFFERENT feature (a multi-frequency batch-tune wizard requiring a user-
// built `params.rows` frequency list) that an earlier draft of this class
// used by mistake - startOneKeyTune with no rows would very likely no-op
// or error against the real bridge. See atr1000_message_parser.cpp's own
// IsTuneStateCmd for the same correction.
namespace hl2::hardware {

class Atr1000Controller : public QObject {
    Q_OBJECT

public:
    /// Confirmed real port - Config/config.json's own "websocket_port".
    static constexpr quint16 DefaultPort = 60001;

    explicit Atr1000Controller(QObject* parent = nullptr);
    ~Atr1000Controller() override;

    Atr1000Controller(const Atr1000Controller&) = delete;
    Atr1000Controller& operator=(const Atr1000Controller&) = delete;

    /// Connects to ws://127.0.0.1:60001. Safe to call again while already
    /// connected/connecting - tears down any existing socket first, same
    /// convention as AntennaSwitchController::Connect. Fails silently (no
    /// exception/crash) if ATR_Control.exe isn't running - just schedules
    /// a reconnect attempt like any other dropped/refused connection.
    void Connect();

    /// Manual disconnect - suppresses the auto-reconnect that would
    /// otherwise follow an unexpected close, same convention as
    /// AntennaSwitchController::Disconnect.
    void Disconnect();

    [[nodiscard]] bool IsConnected() const { return _connected; }
    [[nodiscard]] const Atr1000MeterReading& CurrentMeter() const { return _parser.Meter(); }
    [[nodiscard]] const Atr1000TuneState& CurrentTuneState() const { return _parser.TuneState(); }

    /// quickTune - sent with no params, confirmed real single-button
    /// "tune now at the radio's current live frequency" command (see this
    /// class's own header remarks for the correction from an earlier
    /// startOneKeyTune-based draft). Still worth a live-verify against a
    /// running ATR_Control.exe to confirm it starts a real tune cycle.
    void StartTune();
    /// stopQuickTune - aborts a tune cycle already in progress.
    void StopTune();

signals:
    /// CurrentMeter() changed (a real tuner_meter push arrived).
    void meterUpdated();
    /// CurrentTuneState() changed.
    void tuneStateChanged();
    void connectionStateChanged(bool connected);

private:
    void ScheduleReconnect();
    /// Sends `{"cmd":cmd}`, or `{"cmd":cmd,"params":paramsJson}` if
    /// paramsJson is non-empty (paramsJson is a raw JSON object literal,
    /// e.g. `{"foo":1}` - the caller's responsibility to have it well-
    /// formed, same convention as AntennaSwitchController::Send's own
    /// hand-built JSON strings). No-op while disconnected.
    void Send(const QString& cmd, const QString& paramsJson = QString());
    void TeardownSocket();

    std::unique_ptr<QWebSocket> _socket;
    QTimer* _reconnectTimer = nullptr;
    Atr1000MessageParser _parser;
    bool _connected = false;
    bool _manualDisconnect = false;
    int _reconnectAttempts = 0;
};

} // namespace hl2::hardware
