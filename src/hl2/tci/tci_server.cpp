#include "hl2/tci/tci_server.hpp"

#include <algorithm>
#include <cstring>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

#include <QDateTime>
#include <QByteArray>
#include <QHostAddress>
#include <QHostInfo>
#include <QNetworkDatagram>
#include <QTimer>
#include <QUdpSocket>
#include <QWebSocket>
#include <QWebSocketServer>

#include "hl2/tci/tci_access_policy.hpp"
#include "hl2/tci/tci_discovery.hpp"
#include "hl2/tci/tci_mode_mapper.hpp"

namespace hl2::tci {

using hl2::wdsp::RxMode;

namespace {
std::string KeyerClipCommand(const TciServer::KeyerClip& c) {
    char seconds[32];
    std::snprintf(seconds, sizeof seconds, "%.1f", c.seconds);
    return TciCommand::Format("nn_keyer_clip", {std::to_string(c.slot), seconds, c.name});
}
std::string DecodeCommand(const TciServer::Decode& d) {
    char snr[32];
    std::snprintf(snr, sizeof snr, "%.0f", d.snrDb);
    return TciCommand::Format("nn_dec", {std::to_string(d.utcSeconds), d.mode, snr, std::to_string(d.freqHz), d.call, d.message});
}
// nn_dial_face:screen,header,main,middle,footer,ring,redFrom,style,compass,azimuth,wanted - checked field by field.
std::optional<DialMirror> ParseDialMirror(const TciCommand& cmd) {
    if (cmd.Args.size() != 11) return std::nullopt;
    DialMirror face;
    face.screen = cmd.Args[0];
    static const char* const kScreens[] = {"rx1",    "volume", "rx2",   "rotator", "tx",     "clock",  "status", "filter", "squelch",
                                           "agc",    "noise",  "ps",    "amp",     "antenna", "spots", "decodes", "keyer",
                                           "worldclock"};
    if (std::find(std::begin(kScreens), std::end(kScreens), face.screen) == std::end(kScreens)) return std::nullopt;
    const auto text = [&cmd](size_t i) { return SanitizeWireText(cmd.Args[i], 48); };
    face.header = text(1);
    face.main = text(2);
    face.middle = text(3);
    face.footer = text(4);
    const auto number = [&cmd](size_t i, long long low, long long high) {
        return static_cast<int>(std::clamp<long long>(cmd.ArgLong(i), low, high));
    };
    face.ringPermille = number(5, -1, 1000);
    face.redPermille = number(6, 0, 1000);
    face.style = number(7, 0, 2);
    face.compass = number(8, 0, 1) == 1;
    face.azimuth = number(9, -1, 359);
    face.wanted = number(10, -1, 359);
    return face;
}
std::string KeyerStateCommand(int playing) { return TciCommand::Format("nn_keyer_state", {std::to_string(playing)}); }
} // namespace

namespace {
// This app's own real tunable range, derived from its own kBands table
// (160m low edge to 6m high edge, main_window.cpp) - advertised on the wire
// as VFO_LIMITS (the real tunable span), sourced from this app's own band
// table rather than any external config (a different, HL2-specific real
// number would need re-deriving from this app's own hardware limits if
// kBands is ever found to disagree with them).
constexpr quint32 kMinFrequencyHz = 1'800'000;
constexpr quint32 kMaxFrequencyHz = 54'000'000;

// One decimal place, the precision the spec's own examples use for dBm/W
// ("-71.5"), and locale-independent (snprintf, not QString::number).
std::string Fixed1(double value) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", value);
    return buf;
}

// Spec: sensor sending interval is 30-1000 ms.
constexpr int kMinSensorIntervalMs = 30;
constexpr int kMaxSensorIntervalMs = 1000;
} // namespace

TciServer::TciServer(QObject* parent) : QObject(parent) {}

TciServer::~TciServer() { Stop(); }

void TciServer::Start(quint16 port, const QHostAddress& address) {
    if (_server) return;
    _baselineCaptured = false;
    _port = port;
    _server = new QWebSocketServer("HL2 TCI Server", QWebSocketServer::NonSecureMode, this);
    connect(_server, &QWebSocketServer::newConnection, this, &TciServer::OnNewConnection);
    if (!_server->listen(address, port)) {
        delete _server;
        _server = nullptr;
        _port = 0;
        return;
    }
    StartDiscovery(address);
    // The remote-TX dead-man/time-limit checks and TX_CHRONO pacing run on the server's own timer.
    ApplyGatePolicy();
    _safetyTimer = new QTimer(this);
    _safetyTimer->setInterval(20);
    connect(_safetyTimer, &QTimer::timeout, this, &TciServer::TickSafety);
    _safetyTimer->start();
}

void TciServer::StartDiscovery(const QHostAddress& bindAddress) {
    if (!_discoveryEnabled || bindAddress.isLoopback()) return;   // a server bound to this PC only has nobody to be found by
    _discovery = new QUdpSocket(this);
    if (!_discovery->bind(QHostAddress::AnyIPv4, _discoveryPort, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        delete _discovery;
        _discovery = nullptr;
        return;
    }
    connect(_discovery, &QUdpSocket::readyRead, this, &TciServer::AnswerDiscovery);
}

void TciServer::AnswerDiscovery() {
    while (_discovery && _discovery->hasPendingDatagrams()) {
        const QNetworkDatagram request = _discovery->receiveDatagram(512);
        // Same rule as the connection itself: only local-network peers are answered, never the public internet.
        if (!IsLocalNetworkAddress(request.senderAddress())) continue;
        if (const auto pair = ParsePairRequest(request.data())) {
            // One request at a time: while the operator is deciding on one, others are ignored (no flooding of dialogs).
            if (_pairing) continue;
            _pairing = PendingPairing{request.senderAddress(), static_cast<quint16>(request.senderPort()), pair->nonce};
            if (!_pairingTimer) {
                _pairingTimer = new QTimer(this);
                _pairingTimer->setSingleShot(true);
                connect(_pairingTimer, &QTimer::timeout, this, [this] { ClearPairing(true); });
            }
            _pairingTimer->start(45'000);
            emit PairingRequested(pair->name, pair->code);
            continue;
        }
        if (!IsDiscoveryRequest(request.data())) continue;
        DiscoveredPc pc;
        pc.name = QHostInfo::localHostName();
        pc.port = _port;
        pc.tokenRequired = !_accessToken.isEmpty();
        _discovery->writeDatagram(request.makeReply(BuildDiscoveryReply(pc)));
    }
}

void TciServer::ClearPairing(bool announce) {
    if (_pairingTimer) _pairingTimer->stop();
    if (_pairing) {
        _pairing.reset();
        if (announce) emit PairingExpired();
    }
}

bool TciServer::CompletePairing(bool allow) {
    if (!_pairing || !_discovery) return false;
    const PendingPairing pending = *_pairing;
    ClearPairing(false);
    PairReply reply;
    reply.nonce = pending.nonce;
    reply.allowed = allow && !_accessToken.isEmpty();
    reply.token = reply.allowed ? _accessToken : QString();
    _discovery->writeDatagram(BuildPairReply(reply), pending.address, pending.port);
    return true;
}

void TciServer::Stop() {
    if (!_server) return;
    ClearPairing(true);
    if (_discovery) {
        _discovery->close();
        _discovery->deleteLater();
        _discovery = nullptr;
    }
    // Anything still transmitting on a remote client's behalf ends first, while the clients can still be told.
    if (auto end = _gate.Abort(RemoteTxEnd::ServerStopped, Now())) FinishRemoteTx(*end);
    if (_safetyTimer) {
        _safetyTimer->stop();
        _safetyTimer->deleteLater();
        _safetyTimer = nullptr;
    }
    // Tell each client we are going away (a real close frame) so it reconnects at once instead of
    // waiting for its ping timeout. Detach our handler first: it erases from _clients, which we
    // are iterating and clear below anyway.
    for (auto* client : _clients) {
        client->disconnect(this);
        client->close(QWebSocketProtocol::CloseCodeGoingAway, QStringLiteral("server stopped"));
        client->flush();
        client->deleteLater();
    }
    ClearCtDial();   // the handlers that would have done this were just disconnected
    bool hadClients = !_clients.empty();
    _clients.clear();
    _clientState.clear();
    _audioConverters.clear();
    UpdateAudioSubscriptionMask(); // no clients -> mask 0, so the radio thread stops copying audio
    UpdateIqSubscriptionMask(); // no clients -> mask 0, so the radio thread stops copying IQ
    _server->close();
    _server->deleteLater();
    _server = nullptr;
    _port = 0;
    if (hadClients) emit clientCountChanged();
}

int TciServer::SetAccessToken(const QString& token) {
    if (token == _accessToken) return 0;
    _accessToken = token;
    ApplyGatePolicy(); // removing the token ends any remote TX; the gate needs the new "is a token set" fact
    // Close every live session. Copy first: closing emits disconnected(), which erases from _clients.
    const std::vector<QWebSocket*> live = _clients;
    for (QWebSocket* client : live) client->close(QWebSocketProtocol::CloseCodeGoingAway, "access token changed");
    return static_cast<int>(live.size());
}

void TciServer::SendToCtDial(const std::string& name, const std::vector<std::string>& args) {
    if (!_ctDialOwner || !_ctDial) return;
    std::vector<std::string> clean;
    for (const std::string& arg : args) clean.push_back(SanitizeWireText(arg, 80));
    _ctDialOwner->sendTextMessage(QString::fromStdString(TciCommand::Format(name, clean)));
}

void TciServer::ClearCtDial() {
    _ctDialOwner = nullptr;
    if (!_ctDial) return;
    _ctDial.reset();
    emit ctDialChanged();
}

int TciServer::SetAllowLocalDial(bool allow) {
    if (allow == _allowLocalDial) return 0;
    _allowLocalDial = allow;
    if (allow) return 0;   // a dial already connected keeps what it had until it reconnects
    const std::vector<QWebSocket*> live = _clients;
    int dropped = 0;
    for (QWebSocket* client : live) {
        const auto state = _clientState.find(client);
        if (state != _clientState.end() && state->second.localDial) {
            client->close(QWebSocketProtocol::CloseCodeGoingAway, "local dial access turned off");
            dropped++;
        }
    }
    return dropped;
}

int TciServer::SetAllowTailscale(bool allow) {
    if (allow == _allowTailscale) return 0;
    _allowTailscale = allow;
    if (allow) return 0;
    // Switched off: drop every client that only got in through the Tailscale allowance.
    const std::vector<QWebSocket*> live = _clients;
    int dropped = 0;
    for (QWebSocket* client : live) {
        if (!IsLocalNetworkAddress(client->peerAddress())) {
            client->close(QWebSocketProtocol::CloseCodeGoingAway, "remote access turned off");
            dropped++;
        }
    }
    return dropped;
}

bool TciServer::IsRunning() const { return _server != nullptr; }

int TciServer::ClientCount() const { return static_cast<int>(_clients.size()); }

void TciServer::OnNewConnection() {
    QWebSocket* client = _server->nextPendingConnection();
    if (!client) return;

    // Access control, 2026-09-19 - see tci_access_policy.hpp. Checked BEFORE the
    // socket is wired up or added to _clients, so a refused peer never receives
    // the initialization burst (which discloses frequency/mode/TX state) and
    // can never inject a command.
    auto reject = [this, client](const char* reason) {
        _rejectedCount++;
        emit clientRejected(client->peerAddress().toString(), QString::fromUtf8(reason));
        client->close(QWebSocketProtocol::CloseCodePolicyViolated, QString::fromUtf8(reason));
        client->deleteLater();
    };
    switch (JudgePeer(client->peerAddress(), _allowTailscale, !_accessToken.isEmpty())) {
        case PeerVerdict::Allowed: break;
        case PeerVerdict::TokenRequiredForRemote:
            reject("remote access needs an access token");
            return;
        case PeerVerdict::OutsideLocalNetwork:
            reject("outside local network");
            return;
    }
    const bool localDial = _allowLocalDial && IsLocalDialRequest(client->peerAddress(), client->requestUrl(), client->origin());
    const bool tokenAccepted = !_accessToken.isEmpty() && TokenMatches(TokenFromUrl(client->requestUrl()), _accessToken);
    // Testing option (2026-12-08): an app on the local network that is not a web page may come in, and transmit, without the token.
    const bool openLocal = !tokenAccepted && !localDial && client->origin().isEmpty() && IsLocalNetworkAddress(client->peerAddress());
    if (!_accessToken.isEmpty() && !tokenAccepted && !localDial && !(openLocal && _remotePolicy.allowNoTokenLocal)) {
        reject("bad access token");
        return;
    }

    // A web page from the internet, open in a browser on this PC or network, would otherwise count as a local client (2026-12-04).
    if (!tokenAccepted && IsInternetWebOrigin(client->origin())) {
        reject("a web page from the internet needs the access token");
        return;
    }

    // Hardening: nothing legitimate here is large (commands are tiny, the biggest binary block is
    // 16448 bytes), so refuse to buffer more than 64 KB from any peer.
    client->setMaxAllowedIncomingMessageSize(64 * 1024);
    client->setMaxAllowedIncomingFrameSize(64 * 1024);

    connect(client, &QWebSocket::textMessageReceived, this, &TciServer::OnTextMessageReceived);
    connect(client, &QWebSocket::binaryMessageReceived, this, &TciServer::OnBinaryMessageReceived);
    connect(client, &QWebSocket::disconnected, this, &TciServer::OnSocketDisconnected);
    _clients.push_back(client);
    _clientState[client] = ClientState{}; // meters, IQ and audio are all opt-in per client
    _clientState[client].ConfigureAudio();  // packetizers get their receiver numbers and the spec defaults
    // Only a client that got in WITH a token may ever transmit (TokenMatches ran above; with no
    // token configured everyone gets in, and none of them is authenticated).
    _clientState[client].authenticated = tokenAccepted;
    _clientState[client].localDial = localDial;
    _clientState[client].openLocal = openLocal;
    _clientState[client].dialOnly = localDial && !_accessToken.isEmpty() && !tokenAccepted;
    _clientState[client].dialFeed = localDial || (tokenAccepted && IsDialRequest(client->requestUrl(), client->origin()));
    _clientState[client].connectedAtMs = Now();
    SendInitializationBurst(client);
    emit clientCountChanged();
}

void TciServer::OnSocketDisconnected() {
    auto* client = qobject_cast<QWebSocket*>(sender());
    if (!client) return;
    auto it = std::find(_clients.begin(), _clients.end(), client);
    if (it != _clients.end()) {
        _clients.erase(it);
        _clientState.erase(client);
        if (client == _ctDialOwner) ClearCtDial();
        UpdateIqSubscriptionMask(); // this client may have been the last IQ listener
        UpdateAudioSubscriptionMask(); // ...or the last audio listener
        // If this client was transmitting, the transmission ends NOW - a vanished phone must never
        // leave the radio keyed.
        if (auto end = _gate.OnClientGone(IdOf(client), Now())) FinishRemoteTx(*end);
        client->deleteLater();
        emit clientCountChanged();
    }
}

void TciServer::OnTextMessageReceived(const QString& message) {
    auto* from = qobject_cast<QWebSocket*>(sender());
    const auto commands = TciMessage::ParseAll(message.toStdString());
    // Any valid command from the client that owns a remote TX proves it is still alive (the
    // dead-man heartbeat). Junk does not count: the parser turns ANY text into a "command", so
    // require a plausible TCI command name (short, lower-case letters/digits/underscore), which a
    // stuck client spraying garbage would not produce.
    const bool plausible = std::any_of(commands.begin(), commands.end(), [](const TciCommand& c) {
        if (c.Name.empty() || c.Name.size() > 40) return false;
        return std::all_of(c.Name.begin(), c.Name.end(), [](unsigned char ch) { return std::islower(ch) || std::isdigit(ch) || ch == '_'; });
    });
    if (from && plausible) _gate.Heartbeat(IdOf(from), Now());
    for (const auto& cmd : commands) HandleInboundCommand(cmd, from);
}

void TciServer::HandleInboundCommand(const TciCommand& cmd, QWebSocket* from) {
    try {
        // Inbound wire args: vfo:rx,chan,freqHz ; dds:rx,freqHz ;
        // modulation:rx,MODE - see tci_command.hpp/tci_mode_mapper.hpp's
        // own remarks for how these were verified.
        // TRX (PTT) and TUNE go through RemoteTxGate only - see HandleRemoteTxCommand.
        //
        // Receiver routing, 2026-09-19: arg 0 is the TCI receiver number. 0 =
        // RX1 (unchanged behaviour), 1 = RX2 (only while RX2 is enabled - a
        // client sending to a receiver that isn't running is ignored, not
        // silently applied to RX1 as before). Anything else is ignored.
        const auto rxNumber = [&]() { return cmd.Args.empty() ? -1 : cmd.ArgInt(0); };

        // The CT dial on this PC (see SetAllowLocalDial).
        if (from != nullptr) {
            const auto state = _clientState.find(from);
            if (state != _clientState.end() && state->second.localDial) {
                if (state->second.dialOnly && !IsLocalDialCommand(cmd.Name)) return;
                // The dial never retunes under a transmission, however it was keyed: the filter relays would switch under RF.
                if (_last.transmitting && cmd.Name == "vfo") return;
                if (cmd.Name == "nn_dial_face") {
                    if (const auto face = ParseDialMirror(cmd)) {
                        _ctDialOwner = from;
                        if (_ctDial != face) {
                            _ctDial = face;
                            emit ctDialChanged();
                        }
                    }
                    return;
                }
                if (cmd.Name == "nn_hw_get") {
                    from->sendTextMessage(QString::fromStdString(EncodeHardwareState(_hardwareState)));
                    return;
                }
                if (cmd.Name == "nn_rot_go" || cmd.Name == "nn_rot_stop") {
                    const auto command = ParseHardwareCommand(cmd);
                    const std::string why = !command ? std::string("that is not a valid rotator command")
                                            : !_hardwareHandler ? std::string("rotator control is not available")
                                                                : _hardwareHandler(*command);
                    if (!why.empty()) {
                        _hardwareRefused++;
                        from->sendTextMessage(QString::fromStdString(TciCommand::Format("nn_hw_refused", {SanitizeWireText(why, 80)})));
                    }
                    return;
                }
            }
        }

        // A client that used the access token may not tune or change receiver controls while the operator has "controls" switched off.
        // Token-less legacy clients are unaffected. Listening (audio, IQ, meters) is always allowed; transmit has its own gate.
        if (from != nullptr && !_controlsAllowed && IsControlCommand(cmd.Name)) {
            const auto state = _clientState.find(from);
            // A client let in by the testing option instead of the token is held to the same switch.
            if (state != _clientState.end() &&
                (state->second.authenticated || (state->second.openLocal && _remotePolicy.allowNoTokenLocal && !_accessToken.isEmpty()))) {
                _permissionRefused++;
                return;
            }
        }

        // While a transmission this server must not disturb is running (a REMOTE one, or a Voice Keyer clip or CW send), nothing may
        // change what is being transmitted or where: frequency, mode, split (which moves the TX frequency) and drive are frozen for
        // every client until it ends. (Changing frequency mid-transmission would also switch the filter board's relays under RF.)
        if ((_gate.Keyed() || _keyerPlaying >= 0 || _cwSending) && (cmd.Name == "vfo" || cmd.Name == "dds" || cmd.Name == "modulation" || cmd.Name == "split_enable" ||
                              cmd.Name == "drive" || cmd.Name == "tune_drive")) {
            return;
        }

        if (cmd.Name == "trx") {
            HandleRemoteTxCommand(cmd, from, /*tune=*/false);
        } else if (cmd.Name == "tune") {
            HandleRemoteTxCommand(cmd, from, /*tune=*/true);
        } else if (cmd.Name == "vfo" && cmd.Args.size() >= 3) {
            const double mhz = static_cast<double>(cmd.ArgLong(2)) / 1e6;
            if (rxNumber() == 0) emit frequencyChangeRequested(mhz);
            else if (rxNumber() == 1 && _last.rx2Enabled && cmd.ArgInt(1) == 0) emit rx2FrequencyChangeRequested(mhz);
        } else if (cmd.Name == "dds" && cmd.Args.size() >= 2) {
            const double mhz = static_cast<double>(cmd.ArgLong(1)) / 1e6;
            if (rxNumber() == 0) emit frequencyChangeRequested(mhz);
            else if (rxNumber() == 1 && _last.rx2Enabled) emit rx2FrequencyChangeRequested(mhz);
        } else if (cmd.Name == "modulation" && cmd.Args.size() >= 2) {
            if (auto mode = TryFromTciString(cmd.Arg(1))) {
                if (rxNumber() == 0) emit modeChangeRequested(*mode);
                else if (rxNumber() == 1 && _last.rx2Enabled) emit rx2ModeChangeRequested(*mode);
            }
        } else if (cmd.Name == "iq_samplerate" && !cmd.Args.empty()) {
            // Shared by every client, as in the spec. Only rates the wire can supply by exact
            // decimation are accepted (48/96/192 kHz); anything else (including the spec's
            // 384 kHz, which would need up-sampling) is refused and the requester is told the
            // rate actually in force.
            const int requested = cmd.ArgInt(0);
            if (_iqEncoders[0].SetOutputRate(requested)) {
                _iqEncoders[1].SetOutputRate(requested);
                Broadcast({TciCommand::Format("iq_samplerate", {std::to_string(requested)}),
                           TciCommand::Format("if_limits", {std::to_string(-requested / 2), std::to_string(requested / 2)})});
            } else if (from) {
                from->sendTextMessage(QString::fromStdString(
                    TciCommand::Format("iq_samplerate", {std::to_string(_iqEncoders[0].OutputRate())})));
            }
        } else if ((cmd.Name == "iq_start" || cmd.Name == "iq_stop") && !cmd.Args.empty()) {
            const int rx = cmd.ArgInt(0);
            auto state = _clientState.find(from);
            // Receiver 1 only exists while RX2 is enabled; an unknown receiver is ignored.
            if (state != _clientState.end() && (rx == 0 || (rx == 1 && _last.rx2Enabled))) {
                state->second.iq[rx] = cmd.Name == "iq_start";
                UpdateIqSubscriptionMask();
            }
        } else if (cmd.Name == "nn_phone") {
            if (from) from->sendTextMessage(QString::fromStdString(TciCommand::Format("nn_phone", {"opus", "spectrum"})));
        } else if (cmd.Name == "nn_opus" && !cmd.Args.empty()) {
            auto state = _clientState.find(from);
            if (state != _clientState.end()) {
                state->second.opus = cmd.ArgBool(0);
                for (auto& encoder : state->second.opusRx) encoder.reset();
            }
        } else if (cmd.Name == "nn_spec" && cmd.Args.size() >= 2) {
            const int rx = cmd.ArgInt(0);
            auto state = _clientState.find(from);
            if (state != _clientState.end() && (rx == 0 || (rx == 1 && _last.rx2Enabled))) {
                state->second.spec[rx] = cmd.ArgBool(1);
                UpdateIqSubscriptionMask();
            }
        } else if (cmd.Name == "audio_samplerate" && !cmd.Args.empty()) {
            // Per client (each client hears its own choice): 8/12/24/48 kHz. An unsupported rate is
            // refused and the requester is told the rate actually in force.
            auto state = _clientState.find(from);
            if (state != _clientState.end()) {
                const int requested = cmd.ArgInt(0);
                if (IsSupportedAudioRate(requested)) {
                    state->second.audioRate = requested;
                    state->second.ConfigureAudio();
                }
                from->sendTextMessage(QString::fromStdString(
                    TciCommand::Format("audio_samplerate", {std::to_string(state->second.audioRate)})));
            }
        } else if (cmd.Name == "audio_stream_sample_type" && !cmd.Args.empty()) {
            auto state = _clientState.find(from);
            if (state != _clientState.end()) {
                if (auto type = ParseAudioSampleType(cmd.Arg(0))) {
                    state->second.audioType = *type;
                    state->second.ConfigureAudio();
                } // an unknown type name is ignored, keeping the current one
            }
        } else if (cmd.Name == "audio_stream_channels" && !cmd.Args.empty()) {
            auto state = _clientState.find(from);
            const int channels = cmd.ArgInt(0);
            if (state != _clientState.end() && (channels == 1 || channels == 2)) {
                state->second.audioChannels = channels;
                state->second.ConfigureAudio();
            }
        } else if (cmd.Name == "audio_stream_samples" && !cmd.Args.empty()) {
            // Values per packet (clamped to the spec's 100-2048 by the packetizer); applies to every rate.
            auto state = _clientState.find(from);
            if (state != _clientState.end()) {
                state->second.audioSamples = cmd.ArgInt(0);
                state->second.ConfigureAudio();
            }
        } else if ((cmd.Name == "audio_start" || cmd.Name == "audio_stop") && !cmd.Args.empty()) {
            const int rx = cmd.ArgInt(0);
            auto state = _clientState.find(from);
            // Receiver 1 only exists while RX2 is enabled; an unknown receiver is ignored.
            if (state != _clientState.end() && (rx == 0 || (rx == 1 && _last.rx2Enabled))) {
                state->second.audio[rx] = cmd.Name == "audio_start";
                if (state->second.audio[rx]) state->second.packetizer[rx].Reset(); // start on a clean block boundary
                if (state->second.audio[rx] && state->second.opusRx[rx]) state->second.opusRx[rx]->Reset();
                UpdateAudioSubscriptionMask();
            }
        } else if (cmd.Name == "rx_sensors_enable" && !cmd.Args.empty()) {
            // Per-client meter subscription - see ClientState. arg2 = interval, optional.
            auto state = _clientState.find(from);
            if (state != _clientState.end()) {
                state->second.rxSensors = cmd.ArgBool(0);
                state->second.rxIntervalMs = cmd.Args.size() >= 2
                    ? std::clamp(cmd.ArgInt(1), kMinSensorIntervalMs, kMaxSensorIntervalMs) : 100;
                state->second.lastRxSentMs = 0; // first frame goes out on the next tick
            }
        } else if (cmd.Name == "tx_sensors_enable" && !cmd.Args.empty()) {
            auto state = _clientState.find(from);
            if (state != _clientState.end()) {
                state->second.txSensors = cmd.ArgBool(0);
                state->second.txIntervalMs = cmd.Args.size() >= 2
                    ? std::clamp(cmd.ArgInt(1), kMinSensorIntervalMs, kMaxSensorIntervalMs) : 100;
                state->second.lastTxSentMs = 0;
                state->second.sentTxIdleFrame = true;
            }
        } else if (cmd.Name == "agc_mode" && cmd.Args.size() >= 2) {
            if (auto mode = AgcModeFromTciString(cmd.Arg(1))) emit agcModeChangeRequested(*mode);
        } else if (cmd.Name == "rit_enable" && cmd.Args.size() >= 2) {
            emit ritEnableChangeRequested(cmd.ArgBool(1));
        } else if (cmd.Name == "rit_offset" && cmd.Args.size() >= 2) {
            emit ritOffsetChangeRequested(cmd.ArgInt(1));
        } else if (cmd.Name == "split_enable" && cmd.Args.size() >= 2) {
            emit splitEnableChangeRequested(cmd.ArgBool(1));
        } else if (cmd.Name == "sql_enable" && cmd.Args.size() >= 2) {
            emit squelchEnableChangeRequested(cmd.ArgBool(1));
        } else if (cmd.Name == "sql_level" && cmd.Args.size() >= 2) {
            const double level = cmd.ArgDouble(1);
            if (std::isfinite(level)) emit squelchLevelChangeRequested(level);   // "nan" parses as a number
        } else if (cmd.Name == "rx_volume" && cmd.Args.size() >= 2) {
            // The wire shape is "rx,chan,vol" (3 args) - this app has no
            // sub-channel concept, so the value is whichever of
            // args[1]/args[2] is actually present (accepts either a
            // 2-arg "rx,vol" or the real 3-arg "rx,chan,vol" form).
            const int volume = cmd.ArgInt(cmd.Args.size() >= 3 ? 2 : 1);
            if (rxNumber() == 1) {
                if (_last.rx2Enabled) emit rx2VolumeChangeRequested(volume);
            } else {
                emit rxVolumeChangeRequested(volume); // receiver 0, or a client that omits/garbles the index (previous behaviour)
            }
        } else if (cmd.Name == "rx_nb_enable_ex" && cmd.Args.size() >= 3) {
            int nbIndex = cmd.ArgInt(2);
            if (nbIndex == 0) emit nb1EnableChangeRequested(cmd.ArgBool(1));
            else if (nbIndex == 1) emit nb2EnableChangeRequested(cmd.ArgBool(1));
        } else if (cmd.Name == "rx_nr_enable" && cmd.Args.size() >= 2) {
            emit nrEnableChangeRequested(cmd.ArgBool(1));
        } else if (cmd.Name == "rx_anf_enable" && cmd.Args.size() >= 2) {
            emit anfEnableChangeRequested(cmd.ArgBool(1));
        } else if (cmd.Name == "rx_filter_width_ex" && cmd.Args.size() >= 2) {
            emit filterWidthChangeRequested(std::clamp(cmd.ArgInt(1), 100, 10000));
        } else if (cmd.Name == "drive" && cmd.Args.size() >= 2) {
            emit driveChangeRequested(cmd.ArgInt(1));
        } else if (cmd.Name == "rx_step_att_enabled_ex" && cmd.Args.size() >= 2) {
            emit stepAttenuateEnableChangeRequested(cmd.ArgBool(1));
        } else if (cmd.Name == "rx_step_att_ex" && cmd.Args.size() >= 2) {
            emit stepAttenuateLevelChangeRequested(cmd.ArgInt(1));
        }
    } catch (const std::exception&) {
        // Malformed/out-of-range args from a client - drop the one bad
        // command, keep the connection alive (a tolerant per-command
        // try/catch, so one bad command from a client can't take the
        // whole connection down).
    }
}

namespace {
std::string SpotWire(const TciServer::Spot& s); // defined next to SetSpots
}

void TciServer::SendInitializationBurst(QWebSocket* client) {
    // Real wire keywords/casing/field names verified directly against real
    // TCI client behaviour - see this class's own top-of-file remarks for
    // the specific findings (lowercase keywords, "channels_count" not
    // "channel_count", DEVICE="HERMESLITE"
    // - the real HardwareSpecific.Model.ToString() value for this
    // hardware, not an invented device name).
    //
    // Real bug found 2026-09-07 (ATR_Control.exe: WebSocket connected,
    // "Connected" status shown, but frequency/mode never populated) -
    // this used to build ALL ~20 commands into one combined string and
    // send it as a SINGLE WebSocket text frame. A real TCI client's parser
    // is apparently built/tested to expect one command per WebSocket
    // frame, and doesn't reliably split multiple ';'-terminated commands
    // crammed into one frame - live-verified fix: after switching to one
    // sendTextMessage() call per command, ATR_Control's frequency/mode
    // fields populated correctly for the first time.
    auto send = [client](const std::string& cmd) { client->sendTextMessage(QString::fromStdString(cmd)); };

    send(TciCommand::Format("protocol", {_emulateExpertSdr3Protocol ? "ExpertSDR3" : "Transmission One SDR", "2.0"}));
    send(TciCommand::Format("device", {_emulateSunSdr2Pro ? "SunSDR2PRO" : "HERMESLITE"}));
    const auto self = _clientState.find(client);
    if (self != _clientState.end() && self->second.dialFeed) {   // the dial's own feed; only the dial on this PC may use the rotator
        send(FormatDialCapabilities(self->second.localDial));
        for (const auto& [slot, c] : _keyerClips) send(KeyerClipCommand(c));
        send(KeyerStateCommand(_keyerPlaying));
        send(TciCommand::Format("nn_ps", {_psText}));
        for (const auto& d : _decodes) send(DecodeCommand(d));
    }
    send(TciCommand::Format("receive_only", {"false"}));
    // This app's own REAL receiver count (1) - NOT a hardcoded "2" (a
    // dual-receiver capability this app doesn't have yet - see this class's
    // own top-of-file remarks on why advertising a phantom receiver would
    // mislead a real external client).
    // Advertises 2 only while RX2 is actually enabled (2026-09-19) - it is
    // re-announced from Tick() when RX2 is switched on or off.
    send(TciCommand::Format("trx_count", {_last.rx2Enabled ? "2" : "1"}));
    send(TciCommand::Format("channels_count", {"1"}));
    send(TciCommand::Format("vfo_limits", {std::to_string(kMinFrequencyHz), std::to_string(kMaxFrequencyHz)}));
    // IF span follows the IQ stream rate (48 kHz default -> +-24 kHz, the value this always sent).
    const int iqHalfSpan = _iqEncoders[0].OutputRate() / 2;
    send(TciCommand::Format("if_limits", {std::to_string(-iqHalfSpan), std::to_string(iqHalfSpan)}));
    send(TciCommand::Format("iq_samplerate", {std::to_string(_iqEncoders[0].OutputRate())}));

    std::string modulations;
    for (size_t i = 0; i < 10; i++) {
        if (i > 0) modulations += ",";
        modulations += kAllTciModes[i];
    }
    send(TciCommand::Format("modulations_list", {modulations}));

    send(TciCommand::Format("dds", {"0", std::to_string(static_cast<long long>(_last.frequencyMhz * 1e6))}));
    send(TciCommand::Format("vfo", {"0", "0", std::to_string(static_cast<long long>(_last.frequencyMhz * 1e6))}));
    if (auto tciMode = ToTciString(_last.mode)) send(TciCommand::Format("modulation", {"0", *tciMode}));
    send(TciCommand::Format("tx_enable", {"0", "true"}));
    send(TciCommand::Format("trx", {"0", _last.transmitting ? "true" : "false"}));
    // RX-control state, 2026-08-21 - see this class's own Tick remarks.
    if (auto tciAgcMode = AgcModeToTciString(_last.agcMode)) send(TciCommand::Format("agc_mode", {"0", *tciAgcMode}));
    send(TciCommand::Format("rit_enable", {"0", _last.ritEnabled ? "true" : "false"}));
    send(TciCommand::Format("rit_offset", {"0", std::to_string(_last.ritOffsetHz)}));
    send(TciCommand::Format("split_enable", {"0", _last.splitEnabled ? "true" : "false"}));
    send(TciCommand::Format("sql_enable", {"0", _last.squelchEnabled ? "true" : "false"}));
    send(TciCommand::Format("sql_level", {"0", std::to_string(_last.squelchThresholdDb)}));
    send(TciCommand::Format("rx_volume", {"0", "0", std::to_string(_last.rxVolumePercent)}));
    send(TciCommand::Format("rx_nb_enable_ex", {"0", _last.nb1Enabled ? "true" : "false", "0"}));
    send(TciCommand::Format("rx_nb_enable_ex", {"0", _last.nb2Enabled ? "true" : "false", "1"}));
    send(TciCommand::Format("rx_nr_enable", {"0", _last.nrEnabled ? "true" : "false"}));
    send(TciCommand::Format("rx_anf_enable", {"0", _last.anfEnabled ? "true" : "false"}));
    if (_last.filterWidthHz > 0) send(TciCommand::Format("rx_filter_width_ex", {"0", std::to_string(_last.filterWidthHz)}));
    send(TciCommand::Format("drive", {"0", std::to_string(_last.drivePercent)}));
    send(TciCommand::Format("rx_step_att_enabled_ex", {"0", _last.stepAttenuateEnabled ? "true" : "false"}));
    send(TciCommand::Format("rx_step_att_ex", {"0", std::to_string(_last.stepAttenuateDb)}));
    if (_last.rx2Enabled) {
        const auto rx2Hz = std::to_string(static_cast<long long>(_last.rx2FrequencyMhz * 1e6));
        send(TciCommand::Format("dds", {"1", rx2Hz}));
        send(TciCommand::Format("vfo", {"1", "0", rx2Hz}));
        if (auto tciMode = ToTciString(_last.rx2Mode)) send(TciCommand::Format("modulation", {"1", *tciMode}));
        send(TciCommand::Format("rx_volume", {"1", "0", std::to_string(_last.rx2VolumePercent)}));
    }
    for (const auto& [call, spot] : _spots) send(SpotWire(spot));
    send(TciCommand::Format("ready"));
}

void TciServer::SetIqWireSampleRate(int hz) {
    const int rate = _iqEncoders[0].OutputRate();
    _iqEncoders[0] = IqStreamEncoder(0, hz);
    _iqEncoders[1] = IqStreamEncoder(1, hz);
    // Keep the previously chosen output rate where the new wire rate still allows it.
    _iqEncoders[0].SetOutputRate(rate);
    _iqEncoders[1].SetOutputRate(rate);
}

void TciServer::UpdateIqSubscriptionMask() {
    int mask = 0;
    for (const auto& [client, cs] : _clientState) {
        if (cs.iq[0] || cs.spec[0]) mask |= 1;
        if (cs.iq[1] || cs.spec[1]) mask |= 2;
    }
    const int previous = _iqSubscribedMask.exchange(mask);
    // A stream that just started must not begin with another listener's stale filter history.
    for (int rx = 0; rx < 2; rx++) {
        if ((mask & (1 << rx)) && !(previous & (1 << rx))) {
            _iqEncoders[static_cast<size_t>(rx)].Reset();
            _spectrum[rx].Reset();
        }
    }
}

void TciServer::PushIq(int receiver, const float* i, const float* q, size_t count) {
    if (receiver < 0 || receiver > 1 || count == 0) return;
    if (!(_iqSubscribedMask.load(std::memory_order_relaxed) & (1 << receiver))) return; // nobody listening: no copy, no queueing

    // The server lives on the UI thread and QWebSocket is not thread-safe, so hand the chunk over
    // with a queued call. Bound the backlog so a stalled UI thread can't grow memory without limit.
    constexpr int kMaxQueuedChunks = 8;
    if (_iqQueued.fetch_add(1) >= kMaxQueuedChunks) {
        _iqQueued.fetch_sub(1);
        _iqDropped.fetch_add(1);
        return;
    }
    QMetaObject::invokeMethod(
        this,
        [this, receiver, ci = std::vector<float>(i, i + count), cq = std::vector<float>(q, q + count)] {
            _iqQueued.fetch_sub(1);
            HandleIqChunk(receiver, ci, cq);
        },
        Qt::QueuedConnection);
}

void TciServer::HandleIqChunk(int receiver, const std::vector<float>& i, const std::vector<float>& q) {
    if (!_server) return; // stopped while this was queued
    std::vector<std::vector<uint8_t>> blocks;
    _iqEncoders[static_cast<size_t>(receiver)].Process(i.data(), q.data(), i.size(), blocks);

    // A client whose socket has this much unsent data is on a slow link; skip it (its stream just
    // has a gap, which a spectrum display shrugs off) instead of buffering without bound.
    constexpr qint64 kMaxBufferedBytes = 2 * 1024 * 1024;
    for (auto& [client, cs] : _clientState) {
        if (!cs.iq[receiver]) continue;
        if (client->bytesToWrite() > kMaxBufferedBytes) {
            _iqDropped.fetch_add(1);
            continue;
        }
        for (const auto& block : blocks) {
            client->sendBinaryMessage(QByteArray(reinterpret_cast<const char*>(block.data()), static_cast<qsizetype>(block.size())));
        }
    }

    // Spectrum lines for the phone app: worked out once, only if somebody wants them.
    const bool wanted = std::any_of(_clientState.begin(), _clientState.end(), [receiver](const auto& c) { return c.second.spec[receiver]; });
    if (!wanted) return;
    std::vector<std::vector<uint8_t>> lines;
    std::vector<float> iq;
    for (const auto& block : blocks) {
        if (block.size() <= 64) continue; // the 64-byte stream header, then float32 I/Q
        iq.resize((block.size() - 64) / sizeof(float));
        std::memcpy(iq.data(), block.data() + 64, iq.size() * sizeof(float));
        _spectrum[receiver].Process(iq.data(), iq.size() / 2, Now(), lines);
    }
    for (const auto& line : lines) {
        const auto block = BuildStreamBlockRaw(static_cast<uint32_t>(receiver), static_cast<uint32_t>(_iqEncoders[static_cast<size_t>(receiver)].OutputRate()),
                                               TciSampleType::Int16, static_cast<TciStreamType>(kStreamSpectrum), 1,
                                               static_cast<uint32_t>(line.size()), line.data(), line.size());
        const QByteArray bytes(reinterpret_cast<const char*>(block.data()), static_cast<qsizetype>(block.size()));
        for (auto& [client, cs] : _clientState) {
            if (cs.spec[receiver] && client->bytesToWrite() <= kMaxBufferedBytes) client->sendBinaryMessage(bytes);
        }
    }
}

// ------------------------------------------------------------------------------ remote TX

qint64 TciServer::Now() const { return _clock ? _clock() : QDateTime::currentMSecsSinceEpoch(); }

QWebSocket* TciServer::ClientById(RemoteTxGate::ClientId id) const {
    for (QWebSocket* c : _clients) {
        if (IdOf(c) == id) return c;
    }
    return nullptr;
}

void TciServer::ApplyGatePolicy() {
    RemoteTxPolicy p = _remotePolicy;
    p.tokenConfigured = !_accessToken.isEmpty(); // derived here so the operator can't claim one that isn't set
    if (auto end = _gate.SetPolicy(p, Now())) FinishRemoteTx(*end);
}

void TciServer::SetRemoteTxPolicy(const RemoteTxPolicy& policy) {
    const bool noTokenEnded = _remotePolicy.allowNoTokenLocal && !(policy.allowNoTokenLocal && policy.enabled);
    _remotePolicy = policy;
    // The testing option does nothing on its own: with the master switch off nobody gets in without the token.
    _remotePolicy.allowNoTokenLocal = policy.allowNoTokenLocal && policy.enabled;
    ApplyGatePolicy();
    if (!noTokenEnded) return;
    // Switched off: end any transmission such a client started, and drop it if a token is set (it could not connect now).
    const std::vector<QWebSocket*> live(_clients.begin(), _clients.end());
    for (QWebSocket* client : live) {
        const auto state = _clientState.find(client);
        if (state == _clientState.end() || !state->second.openLocal) continue;
        if (auto end = _gate.OnClientGone(IdOf(client), Now())) FinishRemoteTx(*end);
        if (!_accessToken.isEmpty()) client->close(QWebSocketProtocol::CloseCodePolicyViolated, "access token needed");
    }
}

// ---- the CT dial's own feed ---------------------------------------------------------------------------------------------------------------

void TciServer::SendToDial(const std::vector<std::string>& commands) {
    for (QWebSocket* client : _clients) {
        const auto state = _clientState.find(client);
        if (state == _clientState.end() || !state->second.dialFeed) continue;
        for (const auto& command : commands) client->sendTextMessage(QString::fromStdString(command));
    }
}

void TciServer::SetPureSignalText(const std::string& text) {
    const std::string clean = SanitizeWireText(text, 24);
    if (clean == _psText) return;
    _psText = clean;
    SendToDial({TciCommand::Format("nn_ps", {_psText})});
}

void TciServer::SetKeyerState(const std::vector<KeyerClip>& clips, int playingSlot) {
    std::map<int, KeyerClip> next;
    for (KeyerClip c : clips) {
        if (c.slot < 0 || c.slot > 63 || !(c.seconds > 0.0) || c.seconds > 600.0) continue;
        c.name = SanitizeWireText(c.name, 40);
        next[c.slot] = c;
    }
    std::vector<std::string> changed;
    if (!(next == _keyerClips)) {
        for (const auto& [slot, c] : next) {
            const auto old = _keyerClips.find(slot);
            if (old == _keyerClips.end() || !(old->second == c)) changed.push_back(KeyerClipCommand(c));
        }
        for (const auto& [slot, c] : _keyerClips)
            if (!next.count(slot)) changed.push_back(TciCommand::Format("nn_keyer_clip", {std::to_string(slot), "0", ""}));
        _keyerClips = std::move(next);
    }
    const int playing = playingSlot >= 0 && playingSlot <= 63 ? playingSlot : -1;
    if (playing != _keyerPlaying) {
        _keyerPlaying = playing;
        changed.push_back(KeyerStateCommand(playing));
    }
    if (!changed.empty()) SendToDial(changed);
}

void TciServer::SetHardwareState(const HardwareState& state) {
    _hardwareState = state;
    if (_hardwarePushedAny && _hardwareState == _hardwarePushed) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();   // real clock: a rotator turning must not flood the link
    if (now - _hardwareLastPushMs < 250) return;              // the next tick catches up
    _hardwareLastPushMs = now;
    _hardwarePushed = _hardwareState;
    _hardwarePushedAny = true;
    const QString frame = QString::fromStdString(EncodeHardwareState(_hardwareState));
    for (QWebSocket* client : _clients) {
        const auto found = _clientState.find(client);
        if (found != _clientState.end() && found->second.localDial) client->sendTextMessage(frame);
    }
}

void TciServer::PushDecode(const Decode& in) {
    Decode d = in;
    if (d.utcSeconds < 0 || d.freqHz < 0 || d.freqHz > 1'000'000'000LL || !std::isfinite(d.snrDb)) return;
    d.mode = SanitizeWireText(d.mode, 8);
    d.call = SanitizeWireText(d.call, 24);
    d.message = SanitizeWireText(d.message, 100);
    _decodes.push_back(d);
    while (_decodes.size() > 5) _decodes.pop_front();   // the dial shows the newest few
    SendToDial({DecodeCommand(d)});
}

void TciServer::ClearDecodes() {
    _decodes.clear();
    SendToDial({TciCommand::Format("nn_dec_clear")});
}

std::vector<TciServer::ClientInfo> TciServer::Clients() const {
    std::vector<ClientInfo> out;
    const qint64 now = Now();
    for (const QWebSocket* client : _clients) {
        const auto state = _clientState.find(const_cast<QWebSocket*>(client));
        if (state == _clientState.end()) continue;
        out.push_back({client->peerAddress().toString(), state->second.authenticated, now - state->second.connectedAtMs});
    }
    return out;
}

int TciServer::DisconnectAll(const QString& reason) {
    const std::vector<QWebSocket*> live = _clients;   // copy: closing emits disconnected(), which erases from _clients
    for (QWebSocket* client : live) client->close(QWebSocketProtocol::CloseCodePolicyViolated, reason);
    return static_cast<int>(live.size());
}

QString TciServer::RemoteTxOwnerPeer() const {
    if (!_gate.Keyed()) return {};
    const QWebSocket* c = ClientById(_gate.Owner());
    return c ? c->peerAddress().toString() : QString();
}

qint64 TciServer::RemoteTxHeartbeatAgeMs() const { return _gate.Keyed() ? Now() - _gate.LastHeartbeatMs() : -1; }
qint64 TciServer::RemoteTxKeyedForMs() const { return _gate.Keyed() ? Now() - _gate.KeyedAtMs() : -1; }

void TciServer::FinishRemoteTx(RemoteTxEnd reason) {
    // The gate has already moved to idle. Tell the application to unkey, drop the per-client TX audio
    // state, and tell every client the remote key-down is over (the real transmit state also follows
    // from Tick(), this is just immediate feedback).
    const bool wasTune = _gate.Kind() == RemoteTxKind::Tune;
    for (auto& [client, cs] : _clientState) cs.txUpsampler.reset();
    emit remoteTxUnkeyRequested(QString::fromUtf8(ToString(reason)));
    Broadcast({TciCommand::Format(wasTune ? "tune" : "trx", {"0", "false"})});
}

void TciServer::ReportRemoteKeyResult(bool started) {
    if (started) return;
    if (auto end = _gate.Abort(RemoteTxEnd::NeverStarted, Now())) FinishRemoteTx(*end);
}

void TciServer::HandleRemoteTxCommand(const TciCommand& cmd, QWebSocket* from, bool tune) {
    if (cmd.Args.size() < 2 || from == nullptr) return; // a bare "trx:0;" is a read request - not implemented
    const int transceiver = cmd.ArgInt(0);
    const bool on = cmd.ArgBool(1);
    const qint64 now = Now();
    const char* name = tune ? "tune" : "trx";

    if (!on) {
        // Anyone may ask to stop. This only ever ends a REMOTE transmission - it cannot unkey the
        // local operator, because the gate only knows about remote key-downs.
        if (auto end = _gate.Release(now, IdOf(from))) FinishRemoteTx(*end);
        return;
    }

    auto state = _clientState.find(from);
    if (state == _clientState.end()) return;

    // Signal source: TRX:0,true,tci means "transmit the audio I send you". Without it TCI transmits
    // from the LOCAL microphone, which a remote client must never be able to trigger.
    bool tciSource = false;
    if (!tune && cmd.Args.size() >= 3) {
        std::string src = cmd.Arg(2);
        std::transform(src.begin(), src.end(), src.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        tciSource = src == "tci";
    }

    const bool wasKeyed = _gate.Keyed();
    const auto decision = _gate.RequestKey(IdOf(from), state->second.authenticated || (state->second.openLocal && _remotePolicy.allowNoTokenLocal),
                                           tune ? RemoteTxKind::Tune : RemoteTxKind::Ptt, transceiver, tciSource, now);
    if (!decision.allowed) {
        _remoteTxRefused++;
        emit remoteTxRefused(from->peerAddress().toString(), QString::fromUtf8(ToString(decision.reason)));
        // Tell the requester it is NOT transmitting, so its own PTT indicator reverts.
        from->sendTextMessage(QString::fromStdString(TciCommand::Format(name, {"0", "false"})));
        return;
    }
    if (wasKeyed) return; // the owner repeating its request: that was just a heartbeat

    state->second.txUpsampler.reset(); // start each transmission with a clean filter
    _lastChronoMs = 0;
    emit remoteTxKeyRequested(tune);   // the application presses its own PTT/TUNE (and may report failure back)
}

void TciServer::OnBinaryMessageReceived(const QByteArray& message) {
    auto* from = qobject_cast<QWebSocket*>(sender());
    if (from == nullptr) return;
    // Audio is accepted ONLY from the client that currently owns a remote PTT. Anything else - a
    // stray client, audio while not transmitting, audio during TUNE - is discarded unread.
    if (!_gate.Keyed() || _gate.Kind() != RemoteTxKind::Ptt || _gate.Owner() != IdOf(from)) {
        _txAudioIgnored++;
        return;
    }
    auto state = _clientState.find(from);
    if (state == _clientState.end()) return;
    const auto* bytes = reinterpret_cast<const uint8_t*>(message.constData());
    uint32_t streamType = 0;
    if (message.size() > 64) std::memcpy(&streamType, bytes + 24, sizeof(streamType));
    decltype(ParseTxAudioBlock(bytes, 0)) parsed{};
    if (streamType == kStreamOpusTx) {
        if (!state->second.opusTx) state->second.opusTx = std::make_unique<OpusTxDecoder>();
        parsed.mono = state->second.opusTx->Decode(bytes + 64, static_cast<size_t>(message.size()) - 64);
        parsed.sampleRate = kOpusTxRate;
        parsed.error = TxAudioError::None;
    } else {
        parsed = ParseTxAudioBlock(bytes, static_cast<size_t>(message.size()));
    }
    if (parsed.error != TxAudioError::None || parsed.mono.empty()) {
        _txAudioMalformed++; // a rejected block is NOT a heartbeat
        return;
    }
    _gate.Heartbeat(IdOf(from), Now());

    auto& upsampler = state->second.txUpsampler;
    if (!upsampler || upsampler->InputRate() != parsed.sampleRate) upsampler.emplace(parsed.sampleRate);
    std::vector<float> at48k;
    at48k.reserve(parsed.mono.size() * 6);
    upsampler->Process(parsed.mono.data(), parsed.mono.size(), at48k);
    if (_txAudioSink) _txAudioSink(at48k);
}

void TciServer::TickSafety() {
    if (!_gate.Keyed()) return;
    const qint64 now = Now();
    if (auto end = _gate.Check(now)) {
        FinishRemoteTx(*end);
        return;
    }
    // TX_CHRONO: the spec's "send me audio now" cue for a client transmitting from the TCI audio stream.
    // Paced at 20 ms; the request is sized in the owner's own audio format.
    if (_gate.Kind() == RemoteTxKind::Ptt && now - _lastChronoMs >= 20) {
        _lastChronoMs = now;
        QWebSocket* owner = ClientById(_gate.Owner());
        if (owner != nullptr) {
            const auto state = _clientState.find(owner);
            if (state != _clientState.end()) {
                const auto& cs = state->second;
                const uint32_t length = static_cast<uint32_t>((cs.audioRate / 50) * cs.audioChannels); // 20 ms of samples
                const auto block = BuildStreamBlockRaw(0, static_cast<uint32_t>(cs.audioRate), cs.audioType, TciStreamType::TxChrono,
                                                       static_cast<uint32_t>(cs.audioChannels), length, nullptr, 0);
                owner->sendBinaryMessage(QByteArray(reinterpret_cast<const char*>(block.data()), static_cast<qsizetype>(block.size())));
            }
        }
    }
}

void TciServer::UpdateAudioSubscriptionMask() {
    int mask = 0;
    for (const auto& [client, cs] : _clientState) {
        if (cs.audio[0]) mask |= 1;
        if (cs.audio[1]) mask |= 2;
    }
    _audioSubscribedMask.store(mask);
}

void TciServer::PushAudio(int receiver, const float* mono, size_t count) {
    if (receiver < 0 || receiver > 1 || count == 0) return;
    if (!(_audioSubscribedMask.load(std::memory_order_relaxed) & (1 << receiver))) return; // nobody listening

    // Same hand-off as PushIq: the server lives on the UI thread, so queue a copy, with a bounded backlog.
    constexpr int kMaxQueuedChunks = 16;
    if (_audioQueued.fetch_add(1) >= kMaxQueuedChunks) {
        _audioQueued.fetch_sub(1);
        _audioDropped.fetch_add(1);
        return;
    }
    QMetaObject::invokeMethod(
        this,
        [this, receiver, chunk = std::vector<float>(mono, mono + count)] {
            _audioQueued.fetch_sub(1);
            HandleAudioChunk(receiver, chunk);
        },
        Qt::QueuedConnection);
}

void TciServer::HandleAudioChunk(int receiver, const std::vector<float>& mono) {
    if (!_server) return; // stopped while this was queued

    // Which output rates do this receiver's listeners want? One conversion per distinct rate, shared.
    std::map<int, std::vector<float>> converted;
    for (const auto& [client, cs] : _clientState) {
        if (cs.audio[receiver]) converted.try_emplace(cs.opus ? kOpusRxRate : cs.audioRate);
    }
    for (auto& [rate, samples] : converted) {
        const auto key = std::make_pair(receiver, rate);
        auto it = _audioConverters.find(key);
        if (it == _audioConverters.end()) it = _audioConverters.emplace(key, AudioRateConverter(48000, rate)).first;
        it->second.Process(mono.data(), mono.size(), samples);
    }
    // Forget converters nobody uses any more, so a later subscription starts with clean filter state.
    for (auto it = _audioConverters.begin(); it != _audioConverters.end();) {
        if (it->first.first == receiver && !converted.count(it->first.second)) it = _audioConverters.erase(it);
        else ++it;
    }

    // A client whose socket has this much unsent data is on a slow link; skip it rather than let
    // audio (and its latency) pile up without bound.
    constexpr qint64 kMaxBufferedBytes = 1024 * 1024;
    for (auto& [client, cs] : _clientState) {
        if (!cs.audio[receiver]) continue;
        std::vector<std::vector<uint8_t>> blocks;
        const auto& samples = converted[cs.opus ? kOpusRxRate : cs.audioRate];
        if (cs.opus) {
            if (!cs.opusRx[receiver]) cs.opusRx[receiver] = std::make_unique<OpusRxEncoder>();
            std::vector<std::vector<uint8_t>> packets;
            cs.opusRx[receiver]->Process(samples.data(), samples.size(), packets);
            for (const auto& packet : packets) {
                blocks.push_back(BuildStreamBlockRaw(static_cast<uint32_t>(receiver), kOpusRxRate, TciSampleType::Int16,
                                                     static_cast<TciStreamType>(kStreamOpusRx), 1,
                                                     static_cast<uint32_t>(packet.size()), packet.data(), packet.size()));
            }
        } else {
            cs.packetizer[receiver].Process(samples.data(), samples.size(), blocks);
        }
        if (client->bytesToWrite() > kMaxBufferedBytes) {
            _audioDropped.fetch_add(1);
            continue;
        }
        for (const auto& block : blocks) {
            client->sendBinaryMessage(QByteArray(reinterpret_cast<const char*>(block.data()), static_cast<qsizetype>(block.size())));
        }
    }
}

void TciServer::SendSensors(qint64 nowMs, const TciRxState& state) {
    for (auto& [client, cs] : _clientState) {
        if (cs.rxSensors && nowMs - cs.lastRxSentMs >= cs.rxIntervalMs) {
            cs.lastRxSentMs = nowMs;
            auto send = [client = client](const std::string& cmd) { client->sendTextMessage(QString::fromStdString(cmd)); };
            // rx_channel_sensors is the current form; rx_sensors is deprecated in
            // the spec but older clients still read it, so both are sent.
            send(TciCommand::Format("rx_channel_sensors", {"0", "0", Fixed1(state.smeterDbm)}));
            send(TciCommand::Format("rx_sensors", {"0", Fixed1(state.smeterDbm)}));
            if (state.rx2Enabled) {
                send(TciCommand::Format("rx_channel_sensors", {"1", "0", Fixed1(state.rx2SmeterDbm)}));
                send(TciCommand::Format("rx_sensors", {"1", Fixed1(state.rx2SmeterDbm)}));
            }
        }
        if (cs.txSensors && nowMs - cs.lastTxSentMs >= cs.txIntervalMs) {
            auto send = [client = client](const std::string& cmd) { client->sendTextMessage(QString::fromStdString(cmd)); };
            if (state.transmitting) {
                cs.lastTxSentMs = nowMs;
                cs.sentTxIdleFrame = false;
                // tx_sensors:trx,mic dBm,power W,peak W,swr - peak = the forward reading (see TciRxState).
                send(TciCommand::Format("tx_sensors", {"0", Fixed1(state.txMicDbm), Fixed1(state.txForwardWatts),
                                                       Fixed1(state.txForwardWatts), Fixed1(state.txSwr)}));
            } else if (!cs.sentTxIdleFrame) {
                // One "not transmitting" frame so the client's meters fall back to rest instead of freezing.
                cs.lastTxSentMs = nowMs;
                cs.sentTxIdleFrame = true;
                send(TciCommand::Format("tx_sensors", {"0", "-100.0", "0.0", "0.0", "1.0"}));
            }
        }
    }
}

namespace {
// TCI fields are ','-separated and commands ';'-terminated, so neither may appear inside a field.
std::string CleanSpotField(std::string s) {
    for (char& c : s) if (c == ',' || c == ';' || c == '\r' || c == '\n') c = ' ';
    return s;
}
std::string SpotWire(const TciServer::Spot& s) {
    return TciCommand::Format("spot", {s.callsign, s.mode, std::to_string(s.freqHz), std::to_string(s.argb), s.text});
}
} // namespace

void TciServer::SetSpots(const std::vector<Spot>& spots) {
    // Newest first, one per callsign (TCI keys spots by callsign), capped.
    std::map<std::string, Spot> next;
    for (const auto& in : spots) {
        if (next.size() >= kMaxSpots) break;
        Spot s = in;
        s.callsign = CleanSpotField(s.callsign);
        s.mode = CleanSpotField(s.mode);
        s.text = CleanSpotField(s.text);
        if (s.callsign.empty() || s.freqHz <= 0) continue;
        next.emplace(s.callsign, s); // emplace keeps the first (newest) one
    }
    std::vector<std::string> changed;
    for (const auto& [call, old] : _spots) {
        if (!next.count(call)) changed.push_back(TciCommand::Format("spot_delete", {call}));
    }
    for (const auto& [call, s] : next) {
        auto it = _spots.find(call);
        if (it == _spots.end() || it->second.freqHz != s.freqHz || it->second.mode != s.mode || it->second.text != s.text) {
            changed.push_back(SpotWire(s));
        }
    }
    _spots = std::move(next);
    if (!changed.empty() && !_clients.empty()) Broadcast(changed);
}

void TciServer::Broadcast(const std::vector<std::string>& messages) {
    for (const auto& message : messages) {
        QString qMessage = QString::fromStdString(message);
        for (auto* client : _clients) client->sendTextMessage(qMessage);
    }
}

void TciServer::Tick(const TciRxState& state) {
    if (!_server) return;

    // The application's report of whether the radio is really transmitting. If a remote TX is
    // supposed to be running but the radio isn't (an operator pressed PTT off, a safety trip fired,
    // or it never started), the gate lets go so the two can never disagree for long.
    if (auto end = _gate.OnTransmitState(state.transmitting, Now())) FinishRemoteTx(*end);

    if (!_baselineCaptured) {
        _last = state;
        _baselineCaptured = true;
        return;
    }

    // Real bug found 2026-09-07 - see SendInitializationBurst's own
    // remarks (same one-command-per-WebSocket-frame fix, applied here
    // too so a live retune/mode-change etc. after connect behaves the
    // same as the initial burst).
    std::vector<std::string> changed;
    if (state.frequencyMhz != _last.frequencyMhz) {
        _last.frequencyMhz = state.frequencyMhz;
        auto freqHz = std::to_string(static_cast<long long>(state.frequencyMhz * 1e6));
        changed.push_back(TciCommand::Format("dds", {"0", freqHz}));
        changed.push_back(TciCommand::Format("vfo", {"0", "0", freqHz}));
    }
    if (state.mode != _last.mode) {
        _last.mode = state.mode;
        if (auto tciMode = ToTciString(state.mode)) changed.push_back(TciCommand::Format("modulation", {"0", *tciMode}));
    }
    if (state.transmitting != _last.transmitting) {
        _last.transmitting = state.transmitting;
        changed.push_back(TciCommand::Format("trx", {"0", state.transmitting ? "true" : "false"}));
    }
    // RX-control batch, 2026-08-21 - see TciRxState's own remarks.
    if (state.agcMode != _last.agcMode) {
        _last.agcMode = state.agcMode;
        if (auto tciAgcMode = AgcModeToTciString(state.agcMode)) changed.push_back(TciCommand::Format("agc_mode", {"0", *tciAgcMode}));
    }
    if (state.ritEnabled != _last.ritEnabled) {
        _last.ritEnabled = state.ritEnabled;
        changed.push_back(TciCommand::Format("rit_enable", {"0", state.ritEnabled ? "true" : "false"}));
    }
    if (state.ritOffsetHz != _last.ritOffsetHz) {
        _last.ritOffsetHz = state.ritOffsetHz;
        changed.push_back(TciCommand::Format("rit_offset", {"0", std::to_string(state.ritOffsetHz)}));
    }
    if (state.splitEnabled != _last.splitEnabled) {
        _last.splitEnabled = state.splitEnabled;
        changed.push_back(TciCommand::Format("split_enable", {"0", state.splitEnabled ? "true" : "false"}));
    }
    if (state.squelchEnabled != _last.squelchEnabled) {
        _last.squelchEnabled = state.squelchEnabled;
        changed.push_back(TciCommand::Format("sql_enable", {"0", state.squelchEnabled ? "true" : "false"}));
    }
    if (state.squelchThresholdDb != _last.squelchThresholdDb) {
        _last.squelchThresholdDb = state.squelchThresholdDb;
        changed.push_back(TciCommand::Format("sql_level", {"0", std::to_string(state.squelchThresholdDb)}));
    }
    if (state.rxVolumePercent != _last.rxVolumePercent) {
        _last.rxVolumePercent = state.rxVolumePercent;
        changed.push_back(TciCommand::Format("rx_volume", {"0", "0", std::to_string(state.rxVolumePercent)}));
    }
    if (state.nb1Enabled != _last.nb1Enabled) {
        _last.nb1Enabled = state.nb1Enabled;
        changed.push_back(TciCommand::Format("rx_nb_enable_ex", {"0", state.nb1Enabled ? "true" : "false", "0"}));
    }
    if (state.nb2Enabled != _last.nb2Enabled) {
        _last.nb2Enabled = state.nb2Enabled;
        changed.push_back(TciCommand::Format("rx_nb_enable_ex", {"0", state.nb2Enabled ? "true" : "false", "1"}));
    }
    if (state.nrEnabled != _last.nrEnabled) {
        _last.nrEnabled = state.nrEnabled;
        changed.push_back(TciCommand::Format("rx_nr_enable", {"0", state.nrEnabled ? "true" : "false"}));
    }
    if (state.anfEnabled != _last.anfEnabled) {
        _last.anfEnabled = state.anfEnabled;
        changed.push_back(TciCommand::Format("rx_anf_enable", {"0", state.anfEnabled ? "true" : "false"}));
    }
    if (state.filterWidthHz != _last.filterWidthHz && state.filterWidthHz > 0) {
        _last.filterWidthHz = state.filterWidthHz;
        changed.push_back(TciCommand::Format("rx_filter_width_ex", {"0", std::to_string(state.filterWidthHz)}));
    }
    if (state.drivePercent != _last.drivePercent) {
        _last.drivePercent = state.drivePercent;
        changed.push_back(TciCommand::Format("drive", {"0", std::to_string(state.drivePercent)}));
    }
    if (state.stepAttenuateEnabled != _last.stepAttenuateEnabled) {
        _last.stepAttenuateEnabled = state.stepAttenuateEnabled;
        changed.push_back(TciCommand::Format("rx_step_att_enabled_ex", {"0", state.stepAttenuateEnabled ? "true" : "false"}));
    }
    if (state.stepAttenuateDb != _last.stepAttenuateDb) {
        _last.stepAttenuateDb = state.stepAttenuateDb;
        changed.push_back(TciCommand::Format("rx_step_att_ex", {"0", std::to_string(state.stepAttenuateDb)}));
    }

    // RX2, 2026-09-19. Switching RX2 on/off re-announces trx_count (and, when it
    // comes on, its current state) so a connected client can add or drop the
    // second receiver without reconnecting.
    if (state.rx2Enabled != _last.rx2Enabled) {
        _last.rx2Enabled = state.rx2Enabled;
        changed.push_back(TciCommand::Format("trx_count", {state.rx2Enabled ? "2" : "1"}));
        if (!state.rx2Enabled) {
            // No RX2 IQ to send any more: drop every client's RX2 subscription.
            for (auto& [client, cs] : _clientState) { cs.iq[1] = false; cs.audio[1] = false; cs.spec[1] = false; }
            UpdateAudioSubscriptionMask();
            UpdateIqSubscriptionMask();
        }
        if (state.rx2Enabled) {
            // Force the four fields below to be re-sent with the RX2-on announcement.
            _last.rx2FrequencyMhz = -1.0;
            _last.rx2VolumePercent = -1;
            _last.rx2Mode = static_cast<RxMode>(-1);
        }
    }
    if (state.rx2Enabled) {
        if (state.rx2FrequencyMhz != _last.rx2FrequencyMhz) {
            _last.rx2FrequencyMhz = state.rx2FrequencyMhz;
            auto freqHz = std::to_string(static_cast<long long>(state.rx2FrequencyMhz * 1e6));
            changed.push_back(TciCommand::Format("dds", {"1", freqHz}));
            changed.push_back(TciCommand::Format("vfo", {"1", "0", freqHz}));
        }
        if (state.rx2Mode != _last.rx2Mode) {
            _last.rx2Mode = state.rx2Mode;
            if (auto tciMode = ToTciString(state.rx2Mode)) changed.push_back(TciCommand::Format("modulation", {"1", *tciMode}));
        }
        if (state.rx2VolumePercent != _last.rx2VolumePercent) {
            _last.rx2VolumePercent = state.rx2VolumePercent;
            changed.push_back(TciCommand::Format("rx_volume", {"1", "0", std::to_string(state.rx2VolumePercent)}));
        }
    }

    if (!changed.empty() && !_clients.empty()) Broadcast(changed);

    // Meters go out on their own per-client schedule, independent of whether
    // anything above changed.
    SendSensors(QDateTime::currentMSecsSinceEpoch(), state);
}

} // namespace hl2::tci
