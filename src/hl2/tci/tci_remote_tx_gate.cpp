#include "hl2/tci/tci_remote_tx_gate.hpp"

#include <algorithm>

namespace hl2::tci {

const char* ToString(RemoteTxRefusal reason) {
    switch (reason) {
    case RemoteTxRefusal::None: return "none";
    case RemoteTxRefusal::Disabled: return "remote TX is switched off";
    case RemoteTxRefusal::TokenRequired: return "an access token must be set for remote TX";
    case RemoteTxRefusal::NotAuthenticated: return "client did not present the access token";
    case RemoteTxRefusal::WrongReceiver: return "only transceiver 0 can transmit";
    case RemoteTxRefusal::NeedTciSource: return "PTT must name signal source tci (otherwise it would transmit the local microphone)";
    case RemoteTxRefusal::AlreadyKeyed: return "already transmitting";
    case RemoteTxRefusal::LockedOut: return "locked out after a safety stop - stop sending TX requests, then try again";
    }
    return "refused";
}

const char* ToString(RemoteTxEnd reason) {
    switch (reason) {
    case RemoteTxEnd::Released: return "released by client";
    case RemoteTxEnd::HeartbeatLost: return "heartbeat lost";
    case RemoteTxEnd::TimeLimit: return "time limit reached";
    case RemoteTxEnd::ClientDisconnected: return "client disconnected";
    case RemoteTxEnd::PolicyChanged: return "remote TX switched off";
    case RemoteTxEnd::LocalOverride: return "ended locally";
    case RemoteTxEnd::NeverStarted: return "transmitter did not start";
    case RemoteTxEnd::ServerStopped: return "remote server stopped";
    }
    return "ended";
}

std::optional<RemoteTxEnd> RemoteTxGate::End(RemoteTxEnd reason, std::int64_t nowMs) {
    if (!_keyed) return std::nullopt;
    // Every end EXCEPT the client's own release (or its vanishing, or the server stopping) is a forced
    // end, and locks that client out - otherwise a client that keeps re-asserting its request would
    // simply key again a few milliseconds later. See the LOCKOUT note in the header.
    const bool forced = reason != RemoteTxEnd::Released && reason != RemoteTxEnd::ClientDisconnected &&
                        reason != RemoteTxEnd::ServerStopped;
    if (forced) {
        _lockClient = _owner;
        _lockLastMs = nowMs;
    }
    _keyed = false;
    _owner = 0;
    _sawTransmitting = false;
    return reason;
}

bool RemoteTxGate::LockedOut(ClientId client, std::int64_t nowMs) const {
    return _lockClient != 0 && client == _lockClient && (nowMs - _lockLastMs) < _policy.lockoutQuietMs;
}

std::optional<RemoteTxEnd> RemoteTxGate::SetPolicy(const RemoteTxPolicy& policy, std::int64_t nowMs) {
    _policy = policy;
    // A cutoff must never be configurable out of existence.
    _policy.maxPttMs = std::max(_policy.maxPttMs, 1'000);
    _policy.maxTuneMs = std::max(_policy.maxTuneMs, 1'000);
    _policy.heartbeatMs = std::max(_policy.heartbeatMs, 250);
    _policy.startGraceMs = std::max(_policy.startGraceMs, 250);
    _policy.lockoutQuietMs = std::max(_policy.lockoutQuietMs, 250);
    if (_keyed && (!_policy.enabled || (!_policy.tokenConfigured && !_policy.allowNoTokenLocal))) return End(RemoteTxEnd::PolicyChanged, nowMs);
    return std::nullopt;
}

RemoteTxGate::Decision RemoteTxGate::RequestKey(
    ClientId client, bool authenticated, RemoteTxKind kind, int transceiver, bool tciSource, std::int64_t nowMs) {
    if (!_policy.enabled) return {false, RemoteTxRefusal::Disabled};
    if (!_policy.tokenConfigured && !_policy.allowNoTokenLocal) return {false, RemoteTxRefusal::TokenRequired};
    if (!authenticated) return {false, RemoteTxRefusal::NotAuthenticated};
    if (transceiver != 0) return {false, RemoteTxRefusal::WrongReceiver};
    if (kind == RemoteTxKind::Ptt && !tciSource) return {false, RemoteTxRefusal::NeedTciSource};

    // Locked out after a forced end: each further attempt restarts the quiet period, so a client that
    // is still holding its button (still re-asserting) stays locked out until it lets go.
    if (_lockClient != 0 && client == _lockClient) {
        if ((nowMs - _lockLastMs) < _policy.lockoutQuietMs) {
            _lockLastMs = nowMs;
            return {false, RemoteTxRefusal::LockedOut};
        }
        _lockClient = 0; // it went quiet long enough: the lock is over
    }

    if (_keyed) {
        // The owner repeating the same request is a heartbeat, not a new key-down.
        if (_owner == client && _kind == kind) {
            _lastHeartbeatMs = nowMs;
            return {true, RemoteTxRefusal::None};
        }
        return {false, RemoteTxRefusal::AlreadyKeyed};
    }

    _keyed = true;
    _kind = kind;
    _owner = client;
    _keyedAtMs = nowMs;
    _lastHeartbeatMs = nowMs;
    _sawTransmitting = false;
    return {true, RemoteTxRefusal::None};
}

std::optional<RemoteTxEnd> RemoteTxGate::Release(std::int64_t nowMs, ClientId requester) {
    // Asking to stop is the explicit "I have let go": it clears that client's own lockout.
    if (requester != 0 && requester == _lockClient) _lockClient = 0;
    return End(RemoteTxEnd::Released, nowMs);
}

void RemoteTxGate::Heartbeat(ClientId client, std::int64_t nowMs) {
    if (_keyed && client == _owner) _lastHeartbeatMs = nowMs;
}

std::optional<RemoteTxEnd> RemoteTxGate::Check(std::int64_t nowMs) {
    if (!_keyed) return std::nullopt;
    if (!_policy.enabled || (!_policy.tokenConfigured && !_policy.allowNoTokenLocal)) return End(RemoteTxEnd::PolicyChanged, nowMs);
    if (nowMs - _lastHeartbeatMs > _policy.heartbeatMs) return End(RemoteTxEnd::HeartbeatLost, nowMs);
    const int limit = _kind == RemoteTxKind::Ptt ? _policy.maxPttMs : _policy.maxTuneMs;
    if (nowMs - _keyedAtMs > limit) return End(RemoteTxEnd::TimeLimit, nowMs);
    return std::nullopt;
}

std::optional<RemoteTxEnd> RemoteTxGate::OnClientGone(ClientId client, std::int64_t nowMs) {
    if (client == _lockClient) _lockClient = 0; // the connection is gone; a new one is a new client
    if (_keyed && client == _owner) return End(RemoteTxEnd::ClientDisconnected, nowMs);
    return std::nullopt;
}

std::optional<RemoteTxEnd> RemoteTxGate::OnTransmitState(bool transmitting, std::int64_t nowMs) {
    if (!_keyed) return std::nullopt;
    if (transmitting) {
        _sawTransmitting = true;
        return std::nullopt;
    }
    if (_sawTransmitting) return End(RemoteTxEnd::LocalOverride, nowMs); // it was on, now something local turned it off
    if (nowMs - _keyedAtMs > _policy.startGraceMs) return End(RemoteTxEnd::NeverStarted, nowMs);
    return std::nullopt;
}

} // namespace hl2::tci
