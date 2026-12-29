#pragma once

#include <array>
#include <functional>
#include <atomic>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include <QHostAddress>
#include <QObject>
#include <QString>

#include "hl2/tci/dial_mirror.hpp"
#include "hl2/tci/tci_command.hpp"
#include "hl2/tci/tci_audio_stream.hpp"
#include "hl2/tci/tci_phone_stream.hpp"
#include "hl2/tci/tci_iq_stream.hpp"
#include "hl2/tci/remote_hardware.hpp"
#include "hl2/tci/tci_remote_access.hpp"
#include "hl2/tci/tci_remote_tx_gate.hpp"
#include "hl2/tci/tci_tx_audio.hpp"
#include "hl2/wdsp/wdsp_channel.hpp"

class QWebSocketServer;
class QUdpSocket;
class QWebSocket;
class QTimer;

// TCI v2.0 WebSocket SERVER - HL2 Controller's first server (not client)
// network role, so external TCI-capable software (an antenna tuner
// controller, a logger, etc.) can follow this app's live frequency/mode/TX
// state. Architecture and exact wire syntax verified directly against real
// TCI client behaviour - see tci_command.hpp/tci_mode_mapper.hpp's own
// remarks for the specific findings (e.g. lowercase wire keywords,
// "channels_count" not "channel_count", real device-model string,
// FM-not-NFM outbound). Uses Qt's own QWebSocketServer for the RFC6455
// handshake/framing rather than hand-rolling it - the wire RESULT is an
// identical standard WebSocket connection either way (a real client can't
// tell the difference), same "trust a robust real implementation over
// reinventing a public standard" reasoning this project already applies to
// WDSP itself.
//
// Scope: honors inbound VFO/DDS/MODULATION/AGC_MODE/RIT/SPLIT/SQL/
// RX_VOLUME/RX_NB/RX_NR/DRIVE/RX_STEP_ATT Set commands (this app's own
// command set, worked through incrementally against the wider TCI
// command surface) but NEVER inbound TRX (PTT) or TUNE - this app's own
// TX safety discipline
// (TxSafetyTimer, SwrTripMonitor, the physical PTT button) means a
// network client silently keying the radio (TRX) or starting a full-
// power TUNE carrier (TUNE, the exact same real-world consequence as
// TRX just under a different command name) was out of scope entirely
// until 2026-09-19, when remote operation from a phone was approved:
// TRX/TUNE are now honored ONLY through RemoteTxGate (see the "remote TX"
// section below and tci_remote_tx_gate.hpp) - master switch off by default,
// mandatory access token, heartbeat dead-man, time limits - and never
// bypass the app's own PTT/TUNE controls or their safety layers.
// DRIVE (TX power level)
// IS implemented despite being TX-adjacent - it only stores a value read
// at the NEXT real key-up, it doesn't itself transmit anything.
// DIGL_OFFSET/DIGU_OFFSET are NOT implemented - this app has no
// adjustable digital-mode offset feature to map them to at all (same
// "don't fabricate a feature that doesn't exist" reasoning XIT was
// skipped for).
// TRX_COUNT/CHANNELS_COUNT are this app's own REAL receiver count (1, see
// Start's own remarks) rather than a hardcoded "2" that would reflect a
// dual-receiver capability this app doesn't have - advertising a phantom
// second receiver would mislead a real external client.
namespace hl2::tci {

/// This app's own RX1 state, as far as the TCI server needs to know it -
/// passed to Tick() each UI tick and diffed against the last-broadcast
/// snapshot. Started 2026-08-21 (previously Tick() took frequency/mode/
/// transmitting as three positional args; a struct was overdue once a
/// 4th field - AGC mode - showed up, and is now clearly the right call
/// with a 5th batch (Squelch/Volume/NB/NR) landing the same day) - see
/// TciServer::Tick's own remarks for why this keeps growing (this app's
/// own expansion of the TCI command surface it supports, worked through
/// incrementally).
struct TciRxState {
    double frequencyMhz = 0.0;
    hl2::wdsp::RxMode mode = hl2::wdsp::RxMode::Usb;
    bool transmitting = false;
    hl2::wdsp::AgcMode agcMode = hl2::wdsp::AgcMode::Medium;
    bool ritEnabled = false;
    int ritOffsetHz = 0;
    bool splitEnabled = false;
    // Squelch/Volume/NB/NR batch, 2026-08-21.
    bool squelchEnabled = false;
    double squelchThresholdDb = 0.0;
    // rx_volume's TCI wire unit is dB - this app's own volume control is a
    // plain 0-100 percent slider (TouchSetVolume's own real scale, already
    // shared with the touch console), no independently-sourced dB range to
    // convert against, so the wire value is passed straight through as
    // percent, NOT converted - a deliberate adaptation like PA Settings'
    // own Watt Meter Trim, not a literal unit match.
    int rxVolumePercent = 100;
    bool nb1Enabled = false;
    bool nb2Enabled = false;
    bool nrEnabled = false;
    // Notch and filter width (2026-10-09, for the phone app). anfEnabled is the receiver panel's Notch box (the adaptive notch filter);
    // filterWidthHz is the RX1 filter width spin (100-10000 Hz). RX1 only, like the other receiver controls in this struct.
    bool anfEnabled = false;
    int filterWidthHz = 0;
    // TX drive + step attenuator batch, 2026-08-21. drivePercent is TX
    // power (0-100, _txPowerSpin's own real UI scale) - a stored value
    // read at the NEXT real key-up, NOT itself a transmit trigger, unlike
    // TUNE/TRX (see this header's own top-of-file remarks on why those
    // two specifically stay deferred).
    int drivePercent = 0;
    bool stepAttenuateEnabled = false;
    int stepAttenuateDb = 0;

    // RX2, 2026-09-19 (remote-operation groundwork). trx_count is advertised as
    // 2 only while RX2 is actually enabled; while it is off, inbound commands
    // addressed to receiver 1 are ignored.
    bool rx2Enabled = false;
    double rx2FrequencyMhz = 0.0;
    hl2::wdsp::RxMode rx2Mode = hl2::wdsp::RxMode::Usb;
    int rx2VolumePercent = 100;

    // Meters, 2026-09-19. S-meter values are the app's own S-meter units (dBm,
    // see the S-meter calibration code's own remarks for the formula). Sent
    // to a client only after it opts in with
    // rx_sensors_enable / tx_sensors_enable. txMicDbm/txForwardWatts/txSwr are
    // only meaningful while `transmitting`; the peak power reported is the
    // forward-power reading itself (the app keeps no separate peak-hold).
    double smeterDbm = -133.0;
    double rx2SmeterDbm = -133.0;
    double txMicDbm = -30.0;
    double txForwardWatts = 0.0;
    double txSwr = 1.0;
};

class TciServer : public QObject {
    Q_OBJECT

public:
    explicit TciServer(QObject* parent = nullptr);
    ~TciServer() override;

    TciServer(const TciServer&) = delete;
    TciServer& operator=(const TciServer&) = delete;

    /// Starts listening on `port` (plain ws://, no TLS - the standard
    /// non-secure TCI handshake), bound to `address` (default: every
    /// interface, this method's own previous hardcoded behavior before a
    /// user-facing Bind IP field existed - see SettingsWindow::
    /// BuildTciTab's own remarks). No-ops if already running.
    void Start(quint16 port, const QHostAddress& address = QHostAddress::Any);
    void Stop();

    /// Real root cause found 2026-09-07 (ATR_Control.exe: WebSocket link
    /// connected fine but never populated frequency/mode) - confirmed via
    /// a raw test client that our own initialization burst WAS correct
    /// TCI syntax with a real frequency, so the gap had to be on the
    /// receiving client's own parser. Its "protocol"/"device" fields turned
    /// out to expect ExpertSDR3 by default - ExpertSDR3 is the reference/
    /// canonical TCI implementation most real TCI clients are built
    /// against, so a server that always advertises its own name instead
    /// (this app previously always sent "NN-SDR (C++23)") is a less
    /// compatible path most clients don't expect. Defaults here match that
    /// wider convention (ExpertSDR3 protocol true, SunSDR2PRO device false
    /// - HERMESLITE is already the correct real device string for this
    /// hardware without needing the second emulation).
    void SetEmulateExpertSdr3Protocol(bool enabled) { _emulateExpertSdr3Protocol = enabled; }
    void SetEmulateSunSdr2Pro(bool enabled) { _emulateSunSdr2Pro = enabled; }

    /// Optional access token (see tci_access_policy.hpp). Blank = none
    /// required. When set, a client must connect to ws://host:port/?token=...
    /// or it is closed immediately. Independent of this, connections from
    /// outside the local network are ALWAYS refused - there is deliberately no
    /// setting to allow them.
    ///
    /// Changing the token while running takes effect immediately for everyone:
    /// every already-connected client is disconnected (they must reconnect with
    /// the new token), so rotating a leaked token - or adding one to a server
    /// that was open - cannot leave old sessions alive. Returns how many
    /// clients were disconnected (0 if the token is unchanged).
    int SetAccessToken(const QString& token);
    [[nodiscard]] const QString& AccessToken() const { return _accessToken; }

    /// Remote access over Tailscale (a VPN), 2026-09-20. OFF by default. When on, peers in Tailscale's
    /// 100.64.0.0/10 range are accepted IN ADDITION to the local network - but only while an access token is set
    /// (see JudgePeer). Plain public-internet addresses are still always refused. Turning it off disconnects any
    /// client that is only allowed because of it; returns how many were disconnected.
    int SetAllowTailscale(bool allow);
    [[nodiscard]] bool AllowTailscale() const { return _allowTailscale; }
    /// The Loupedeck CT dial plugged into THIS PC (2026-11-30, user: it should not need a token for anything). While on (the
    /// default), a connection that comes from this PC itself, is not from a web page and says it is the dial (IsLocalDialRequest)
    /// gets in without the access token and may move or stop the rotator. Without a token it
    /// is limited to tuning, receive volume, the meters and the rotator; it can never transmit. The "client=t1dial" mark is not
    /// a password: another program on this PC could claim it. Turning this off disconnects such connections; returns how many.
    int SetAllowLocalDial(bool allow);
    [[nodiscard]] bool AllowLocalDial() const { return _allowLocalDial; }
    /// What the CT dial on this PC says its screen is showing; nothing while no T1 dial screen is up (or it has not said).
    [[nodiscard]] const std::optional<DialMirror>& CtDial() const { return _ctDial; }
    /// Sends the CT's dial a command ("nn_dial_place" or "nn_dial_daylight"); nothing while no CT screen is showing.
    void SendToCtDial(const std::string& name, const std::vector<std::string>& args);
    [[nodiscard]] int RejectedCount() const { return _rejectedCount; }

    // ---------------------------------------------------------------- remote TX (2026-09-19)
    //
    // A connected client may key the transmitter (TRX ... tci / TUNE) and send its own
    // microphone audio (TX_AUDIO_STREAM), but ONLY through the safety gate in
    // tci_remote_tx_gate.hpp - master switch (off by default), mandatory access token, PTT
    // only with signal source "tci", heartbeat, time limits, unkey on disconnect. The server
    // never touches the radio itself: it asks the application (signals below) to press the
    // operator's own PTT/TUNE controls, so every local protection stays underneath.

    /// The operator's remote-TX settings. `enabled` is the master switch and `tokenConfigured`
    /// is filled in by the server itself from the access token. Applying a policy that no longer
    /// allows remote TX ends a running remote TX immediately.
    void SetRemoteTxPolicy(const RemoteTxPolicy& policy);
    [[nodiscard]] const RemoteTxPolicy& RemoteTxPolicySnapshot() const { return _remotePolicy; }

    [[nodiscard]] bool RemoteTxKeyed() const { return _gate.Keyed(); }
    [[nodiscard]] bool RemoteTxIsTune() const { return _gate.Keyed() && _gate.Kind() == RemoteTxKind::Tune; }
    /// Peer address of the client that owns the current remote TX, or empty.
    [[nodiscard]] QString RemoteTxOwnerPeer() const;
    /// Milliseconds since the owner last proved it is alive, or -1 when nothing is keyed. The
    /// application's own independent watchdog reads this, so a fault in the server's timer
    /// cannot by itself leave the transmitter on.
    [[nodiscard]] qint64 RemoteTxHeartbeatAgeMs() const;
    [[nodiscard]] qint64 RemoteTxKeyedForMs() const;
    [[nodiscard]] int RemoteTxRefusedCount() const { return _remoteTxRefused; }
    [[nodiscard]] int TxAudioMalformedCount() const { return _txAudioMalformed; }
    [[nodiscard]] int TxAudioIgnoredCount() const { return _txAudioIgnored; }

    /// The application reports whether it actually keyed the radio after remoteTxKeyRequested.
    /// `false` releases the gate at once.
    void ReportRemoteKeyResult(bool started);

    /// Where accepted, decoded remote microphone audio (mono, 48 kHz, clamped) goes.
    void SetTxAudioSink(std::function<void(const std::vector<float>&)> sink) { _txAudioSink = std::move(sink); }

    /// One pass of the remote-TX safety checks and TX_CHRONO pacing. Called every 20 ms by the
    /// server's own timer; public so tests can drive it with a fake clock.
    void TickSafety();
    void SetClockForTesting(std::function<qint64()> clock) { _clock = std::move(clock); }

    // ---------------------------------------------------------------- what token clients may do, and the roster

    /// "Controls": may a client that connected WITH the access token (a phone, say) tune and change receiver controls? On by default.
    /// Token-less local TCI programs are not restricted. Listening is always allowed; transmit has its own gate (above).
    void SetRemoteControlsAllowed(bool allowed) { _controlsAllowed = allowed; }
    [[nodiscard]] bool RemoteControlsAllowed() const { return _controlsAllowed; }
    /// Inbound control commands ignored because the sender used the token and "controls" is off.
    [[nodiscard]] int PermissionRefusedCount() const { return _permissionRefused; }

    /// Who is connected, for the operator's roster.
    struct ClientInfo {
        QString peer;
        bool authenticated = false;   // connected with the access token
        qint64 connectedMs = 0;
    };
    [[nodiscard]] std::vector<ClientInfo> Clients() const;
    /// Closes every client with `reason` (the operator's kill switch); also ends any remote transmission via the normal disconnect path.
    /// Returns how many were disconnected.
    int DisconnectAll(const QString& reason);

    // ---------------------------------------------------------------- the Loupedeck CT dial's own feed
    //
    // Private `nn_` commands, sent only to the dial: a connection that says it is the dial and is either on this PC (see
    // SetAllowLocalDial) or used the access token. No other client is ever sent them.

    /// The Voice Keyer's recorded clips and the slot playing now (-1 = none): `nn_keyer_clip:slot,seconds,name;` (seconds 0 = gone)
    /// and `nn_keyer_state:slot;`. While a clip plays, frequency, mode, split and drive are frozen for every client.
    struct KeyerClip {
        int slot = 0;
        std::string name;      // already free of ; , : and control characters
        double seconds = 0.0;
        bool operator==(const KeyerClip&) const = default;
    };
    void SetKeyerState(const std::vector<KeyerClip>& clips, int playingSlot);
    /// The CW keyer is sending: the same freeze as for a clip.
    void SetCwState(bool sending) { _cwSending = sending; }

    /// Digital decodes: `nn_dec:utcSeconds,mode,snr,freqHz,call,message;`. A dial that connects later gets the newest few first. The call
    /// and message lose `;` `,` `:` and control characters and are cut.
    struct Decode {
        long long utcSeconds = 0;
        std::string mode;
        double snrDb = 0.0;
        long long freqHz = 0;
        std::string call;
        std::string message;
    };
    void PushDecode(const Decode& decode);
    void ClearDecodes();   // `nn_dec_clear;` - the operator cleared the list
    /// What the PureSignal badge says ("Off", "Corrected" ...): `nn_ps:text;`. Only changes go out.
    void SetPureSignalText(const std::string& text);

    /// The amplifier, antenna switch and rotator, for the dial on this PC only: it may read all three and move or stop the rotator.
    /// SetHardwareState sends only changes, at most 4 a second. The handler applies a rotator command and returns an EMPTY string if it
    /// was done or the reason it was refused.
    using HardwareHandlerFn = std::function<std::string(const HardwareCommand&)>;
    void SetHardwareHandler(HardwareHandlerFn handler) { _hardwareHandler = std::move(handler); }
    void SetHardwareState(const HardwareState& state);
    [[nodiscard]] int HardwareRefusedCount() const { return _hardwareRefused; }

    [[nodiscard]] bool IsRunning() const;
    [[nodiscard]] quint16 Port() const { return _port; }

    /// Phone discovery (see tci_discovery.hpp): while the server runs on a non-loopback address it answers the phone app's UDP
    /// "is there a PC here?" broadcast, local-network peers only. On by default; set before Start.
    void SetDiscoveryEnabled(bool enabled) { _discoveryEnabled = enabled; }
    void SetDiscoveryPort(quint16 port) { _discoveryPort = port; }   // tests use their own port

    /// Answers the pairing request that is waiting (see PairingRequested). Allowed: the phone is sent the current access token, which
    /// the caller must make sure exists first. Returns false when there is nothing waiting any more (it timed out, or was replaced).
    bool CompletePairing(bool allow);
    [[nodiscard]] bool DiscoveryActive() const { return _discovery != nullptr; }
    [[nodiscard]] int ClientCount() const;

    /// Receiver IQ stream (TCI spec 3.4), 2026-09-19 - what a phone/TCI client
    /// uses to draw its own spectrum/waterfall. A client sends IQ_SAMPLERATE
    /// (48000/96000/192000, the wire rate is the ceiling) and IQ_START:rx;
    /// the server then sends binary IQ_STREAM blocks (see tci_iq_stream.hpp).
    /// The rate is shared by all clients, as in the spec.
    void SetIqWireSampleRate(int hz);
    [[nodiscard]] int IqSampleRate() const { return _iqEncoders[0].OutputRate(); }

    /// Called from the radio's receive thread with a raw pre-demod IQ chunk for
    /// TCI receiver `receiver` (0 = RX1, 1 = RX2). Thread-safe and cheap when no
    /// client is subscribed (one atomic read). Otherwise the chunk is copied and
    /// handed to the server's own thread; if that thread falls behind, chunks
    /// are DROPPED rather than queued without limit (counted in
    /// IqDroppedChunks()), and a client whose socket is backed up is skipped.
    void PushIq(int receiver, const float* i, const float* q, size_t count);
    [[nodiscard]] int IqDroppedChunks() const { return _iqDropped.load(); }

    /// Receiver audio stream (TCI spec 3.4, RX_AUDIO_STREAM), 2026-09-19 - the
    /// demodulated audio a phone plays. `mono` is the receiver's real 48 kHz
    /// audio (after the app's limiter, before any local volume), pushed from the
    /// radio's receive thread under the same TX-mute gate as the speaker. Each
    /// client picks its own rate (AUDIO_SAMPLERATE 8/12/24/48 kHz), sample type,
    /// channel count and block size, and starts/stops with AUDIO_START/AUDIO_STOP
    /// per receiver. Thread-safe, near-free with no listeners, bounded backlog
    /// (drops are counted), and a client with a backed-up socket is skipped -
    /// exactly like PushIq.
    void PushAudio(int receiver, const float* mono, size_t count);
    [[nodiscard]] int AudioDroppedChunks() const { return _audioDropped.load(); }

    /// Called once per UI tick (matches the established polling pattern
    /// this project already uses for AntennaSwitchController::SendBand/
    /// JumaController - this app has no granular per-field change events,
    /// so diffing against the last-broadcast snapshot each tick is this
    /// project's own general convention). Broadcasts only what actually
    /// changed since the last tick, batched into one frame per client
    /// (multiple ';'-terminated commands). NOT extended to remote PTT
    /// (trx Set) yet - deliberately deferred pending an explicit decision,
    /// see this class's own top-of-file remarks.
    void Tick(const TciRxState& state);

    /// One DX spot pushed to clients (TCI `spot:CALL,MODE,FREQ_HZ,ARGB,TEXT;`). Receive-only information for the
    /// phone: nothing here can key or tune anything.
    struct Spot {
        std::string callsign;
        std::string mode;
        long long freqHz = 0;
        unsigned argb = 0xFFFFD060u;
        std::string text;
    };
    /// Replaces the spot list clients see (newest first, one per callsign, capped at kMaxSpots). Sends only the
    /// difference to connected clients (`spot:` for new/changed, `spot_delete:` for gone); a client that connects
    /// later gets the full list in its initialization burst.
    void SetSpots(const std::vector<Spot>& spots);
    static constexpr size_t kMaxSpots = 300;

signals:
    void clientCountChanged();
    /// CtDial() has changed.
    void ctDialChanged();
    /// A phone on the local network asked to be given the access token. The operator must decide: nothing is sent until
    /// CompletePairing(true). `code` is the 4 digits the phone is showing, for the operator to compare.
    void PairingRequested(const QString& phoneName, const QString& code);
    /// The waiting request ran out of time (or the server stopped); a dialog still showing it should close.
    void PairingExpired();
    /// A connection was refused: `reason` is "outside local network" or
    /// "bad access token". Never carries the presented token.
    void clientRejected(const QString& peer, const QString& reason);
    /// A connected TCI client sent a VFO/DDS Set command - a legitimate
    /// retune request, same as this app's own frequency field.
    void frequencyChangeRequested(double frequencyMhz);
    /// A connected TCI client sent a MODULATION Set command.
    void modeChangeRequested(hl2::wdsp::RxMode mode);
    /// A connected TCI client sent an AGC_MODE Set command.
    void agcModeChangeRequested(hl2::wdsp::AgcMode mode);
    /// A connected TCI client sent a RIT_ENABLE Set command.
    void ritEnableChangeRequested(bool enabled);
    /// A connected TCI client sent a RIT_OFFSET Set command.
    void ritOffsetChangeRequested(int offsetHz);
    /// A connected TCI client sent a SPLIT_ENABLE Set command.
    void splitEnableChangeRequested(bool enabled);
    /// A connected TCI client sent an SQL_ENABLE Set command.
    void squelchEnableChangeRequested(bool enabled);
    /// A connected TCI client sent an SQL_LEVEL Set command.
    void squelchLevelChangeRequested(double thresholdDb);
    /// A connected TCI client sent an RX_VOLUME Set command - see
    /// TciRxState::rxVolumePercent's own remarks on the unit adaptation.
    void rxVolumeChangeRequested(int percent);
    /// A connected TCI client sent an RX_NB_ENABLE_EX Set command with
    /// nbIndex 0 (this app's own NB1) or 1 (NB2).
    void nb1EnableChangeRequested(bool enabled);
    void nb2EnableChangeRequested(bool enabled);
    /// A connected TCI client sent an RX_NR_ENABLE Set command - this
    /// app's single NR stage (no NR1-4 split like the extended
    /// rx_nr_enable_ex variant of the command has, so that variant isn't
    /// implemented).
    void nrEnableChangeRequested(bool enabled);
    /// RX_ANF_ENABLE (the TCI notch/auto-notch switch) -> this app's Notch box. RX1 only.
    void anfEnableChangeRequested(bool enabled);
    /// RX_FILTER_WIDTH_EX:rx,hz - an extension command of this app (TCI has only low/high edges): the RX1 filter width in Hz.
    void filterWidthChangeRequested(int widthHz);
    /// A connected TCI client sent a DRIVE Set command - stores a value
    /// only, see TciRxState::drivePercent's own remarks on why this is
    /// safe to implement despite being TX-adjacent.
    void driveChangeRequested(int percent);
    /// A connected TCI client sent an RX_STEP_ATT_ENABLED_EX Set command.
    void stepAttenuateEnableChangeRequested(bool enabled);
    /// A connected TCI client sent an RX_STEP_ATT_EX Set command.
    void stepAttenuateLevelChangeRequested(int stepAttenuateDb);
    /// RX2 (TCI receiver 1) equivalents of the frequency/mode/volume Set
    /// commands. Only emitted while RX2 is enabled (TciRxState::rx2Enabled).
    void rx2FrequencyChangeRequested(double frequencyMhz);
    void rx2ModeChangeRequested(hl2::wdsp::RxMode mode);
    void rx2VolumeChangeRequested(int percent);

    /// A client passed every remote-TX check and wants to transmit. The application must key
    /// through its own PTT (`tune == false`) or TUNE (`tune == true`) control - and call
    /// ReportRemoteKeyResult(false) if it cannot.
    void remoteTxKeyRequested(bool tune);
    /// Remote TX must end now (`reason` is human-readable: heartbeat lost, time limit, ...).
    void remoteTxUnkeyRequested(const QString& reason);
    /// A TX request was refused (peer + reason), for the operator's status line.
    void remoteTxRefused(const QString& peer, const QString& reason);

private slots:
    void OnBinaryMessageReceived(const QByteArray& message);
    void OnNewConnection();
    void OnTextMessageReceived(const QString& message);
    void OnSocketDisconnected();

private:
    void SendInitializationBurst(QWebSocket* client);
    void HandleInboundCommand(const TciCommand& cmd, QWebSocket* from);
    void Broadcast(const std::vector<std::string>& messages);
    void SendSensors(qint64 nowMs, const TciRxState& state);
    void HandleIqChunk(int receiver, const std::vector<float>& i, const std::vector<float>& q);
    void UpdateIqSubscriptionMask();
    void HandleAudioChunk(int receiver, const std::vector<float>& mono);
    void UpdateAudioSubscriptionMask();
    void HandleRemoteTxCommand(const TciCommand& cmd, QWebSocket* from, bool tune);
    void FinishRemoteTx(RemoteTxEnd reason);
    void ApplyGatePolicy();
    [[nodiscard]] qint64 Now() const;
    [[nodiscard]] static RemoteTxGate::ClientId IdOf(const QWebSocket* client) { return reinterpret_cast<RemoteTxGate::ClientId>(client); }
    [[nodiscard]] QWebSocket* ClientById(RemoteTxGate::ClientId id) const;

    /// Per-client meter subscription (rx_sensors_enable / tx_sensors_enable).
    /// Intervals are clamped to the spec's 30-1000 ms; the effective rate is
    /// also bounded by how often Tick() runs.
    struct ClientState {
        bool rxSensors = false;
        int rxIntervalMs = 100;
        qint64 lastRxSentMs = 0;
        bool txSensors = false;
        int txIntervalMs = 100;
        qint64 lastTxSentMs = 0;
        bool sentTxIdleFrame = true; // true = the client already has the "not transmitting" zeros
        bool iq[2] = {false, false}; // IQ_START'd receivers

        // Receiver audio (RX_AUDIO_STREAM): this client's own format, defaults per the spec
        // (48 kHz, float32, 2 channels, the rate's default block size).
        bool audio[2] = {false, false}; // AUDIO_START'd receivers
        int audioRate = 48000;
        TciSampleType audioType = TciSampleType::Float32;
        int audioChannels = 2;
        int audioSamples = 0; // 0 = default for the rate
        AudioPacketizer packetizer[2];

        // Remote TX: true only if the server had an access token when this client connected
        // (a connection that got in without a token can never transmit).
        bool authenticated = false;
        bool openLocal = false;     // no token, on the local network, not a web page: may transmit while allowNoTokenLocal is on
        bool localDial = false;     // the CT dial on this PC (see SetAllowLocalDial): may use the rotator
        bool dialOnly = false;      // ...and got in without the token the server has: only the dial's own commands are obeyed
        bool dialFeed = false;      // is sent the dial's own nn_ commands
        qint64 connectedAtMs = 0;
        std::optional<AudioUpsampler> txUpsampler; // this client's TX audio -> 48 kHz, built per rate on demand
        // The phone app's low-data streams (see tci_phone_stream.hpp).
        bool opus = false;
        bool spec[2] = {false, false};
        std::unique_ptr<OpusRxEncoder> opusRx[2];
        std::unique_ptr<OpusTxDecoder> opusTx;
        void ConfigureAudio() {
            for (int rx = 0; rx < 2; rx++) packetizer[rx].Configure(static_cast<uint32_t>(rx), audioRate, audioType, audioChannels, audioSamples);
        }
    };

    QWebSocketServer* _server = nullptr;
    QUdpSocket* _discovery = nullptr;
    bool _discoveryEnabled = true;
    quint16 _discoveryPort = 50002;   // hl2::tci::kDiscoveryPort
    void StartDiscovery(const QHostAddress& bindAddress);
    void AnswerDiscovery();
    struct PendingPairing {
        QHostAddress address;
        quint16 port = 0;
        QString nonce;
    };
    std::optional<PendingPairing> _pairing;
    QTimer* _pairingTimer = nullptr;
    void ClearPairing(bool announce);
    std::vector<QWebSocket*> _clients;
    std::map<QWebSocket*, ClientState> _clientState;

    // IQ stream. Wire rate is RxWireSampleRate (192 kHz) in the app; the mask
    // has bit r set while at least one client is subscribed to receiver r, so
    // the radio thread can skip the copy entirely when nobody is listening.
    std::array<IqStreamEncoder, 2> _iqEncoders{IqStreamEncoder(0, 192000), IqStreamEncoder(1, 192000)};
    std::atomic<int> _iqSubscribedMask{0};
    std::atomic<int> _iqQueued{0};
    std::atomic<int> _iqDropped{0};
    SpectrumLines _spectrum[2];

    // Receiver audio: one shared rate converter per (receiver, output rate) that
    // at least one subscribed client uses (created on demand, erased when unused,
    // so a fresh subscription always starts with clean filter state).
    std::map<std::pair<int, int>, AudioRateConverter> _audioConverters;
    std::atomic<int> _audioSubscribedMask{0};
    std::atomic<int> _audioQueued{0};
    std::atomic<int> _audioDropped{0};
    quint16 _port = 0;
    bool _controlsAllowed = true;
    int _permissionRefused = 0;
    std::map<int, KeyerClip> _keyerClips;
    int _keyerPlaying = -1;                 // the slot playing now (from the application), -1 = none
    bool _cwSending = false;                // a CW send is under way (from the application)
    std::deque<Decode> _decodes;            // the newest few, kept so a dial that connects later can be caught up
    HardwareHandlerFn _hardwareHandler;
    HardwareState _hardwareState;           // the latest the application gave us
    HardwareState _hardwarePushed;          // what the dial last received
    bool _hardwarePushedAny = false;
    qint64 _hardwareLastPushMs = 0;
    int _hardwareRefused = 0;
    void SendToDial(const std::vector<std::string>& commands);
    std::string _psText = "Off";
    QString _accessToken;
    bool _allowTailscale = false;
    bool _allowLocalDial = true;
    std::optional<DialMirror> _ctDial;
    QWebSocket* _ctDialOwner = nullptr;   // which connection said it; its going clears it
    void ClearCtDial();
    int _rejectedCount = 0;

    // Remote TX. _gate decides; _remotePolicy is what the operator set (tokenConfigured is derived).
    RemoteTxGate _gate;
    RemoteTxPolicy _remotePolicy;
    QTimer* _safetyTimer = nullptr;
    std::function<qint64()> _clock; // empty = the real clock
    std::function<void(const std::vector<float>&)> _txAudioSink;
    qint64 _lastChronoMs = 0;
    int _remoteTxRefused = 0;
    int _txAudioMalformed = 0;
    int _txAudioIgnored = 0;

    // See SetEmulateExpertSdr3Protocol/SetEmulateSunSdr2Pro's own remarks -
    // defaults match the wider real-world convention exactly.
    bool _emulateExpertSdr3Protocol = true;
    bool _emulateSunSdr2Pro = false;

    // Last-broadcast snapshot for Tick()'s own diffing - see its remarks.
    bool _baselineCaptured = false;
    TciRxState _last;
    std::map<std::string, Spot> _spots; // by callsign, what clients currently hold
};

} // namespace hl2::tci
