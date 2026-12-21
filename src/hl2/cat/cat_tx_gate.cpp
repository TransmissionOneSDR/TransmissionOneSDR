#include "hl2/cat/cat_tx_gate.hpp"

#include <algorithm>

namespace hl2::cat {

const char* ToString(CatTxRefusal reason) {
    switch (reason) {
    case CatTxRefusal::None: return "none";
    case CatTxRefusal::Disabled: return "CAT PTT is switched off";
    case CatTxRefusal::AlreadyKeyed: return "the radio is already transmitting";
    case CatTxRefusal::LockedOut: return "locked out after a forced end";
    }
    return "?";
}

const char* ToString(CatTxEnd reason) {
    switch (reason) {
    case CatTxEnd::Released: return "released (RX)";
    case CatTxEnd::TimeLimit: return "time limit";
    case CatTxEnd::PortGone: return "CAT port closed";
    case CatTxEnd::PolicyChanged: return "CAT PTT switched off";
    case CatTxEnd::LocalOverride: return "ended locally";
    case CatTxEnd::NeverStarted: return "never started";
    }
    return "?";
}

std::optional<CatTxEnd> CatTxGate::SetPolicy(const CatTxPolicy& policy, std::int64_t nowMs) {
    _policy = policy;
    _policy.maxTxMs = std::clamp(_policy.maxTxMs, 1'000, 600'000);
    _policy.startGraceMs = std::max(_policy.startGraceMs, 250);
    _policy.lockoutQuietMs = std::max(_policy.lockoutQuietMs, 250);
    if (!_policy.allowPtt && _keyed) return End(CatTxEnd::PolicyChanged, nowMs, /*forced=*/false);
    return std::nullopt;
}

bool CatTxGate::LockedOut(int port, std::int64_t nowMs) const {
    return _lockPort == port && (nowMs - _lockLastMs) < _policy.lockoutQuietMs;
}

CatTxGate::Decision CatTxGate::RequestKey(int port, bool otherTransmitting, std::int64_t nowMs) {
    if (!_policy.allowPtt) return {false, CatTxRefusal::Disabled};
    if (_lockPort == port) {
        // Still asserting after a forced end: refused, and the quiet period restarts from this request.
        if (LockedOut(port, nowMs)) {
            _lockLastMs = nowMs;
            return {false, CatTxRefusal::LockedOut};
        }
        _lockPort = -1; // it went quiet long enough
    }
    if (_keyed) {
        if (_owner == port) return {true, CatTxRefusal::None}; // re-asserting while it owns the key: harmless
        return {false, CatTxRefusal::AlreadyKeyed};
    }
    if (otherTransmitting) return {false, CatTxRefusal::AlreadyKeyed};
    _keyed = true;
    _owner = port;
    _keyedAtMs = nowMs;
    _sawTransmitting = false;
    return {true, CatTxRefusal::None};
}

std::optional<CatTxEnd> CatTxGate::Release(std::int64_t nowMs, int requester) {
    if (requester >= 0 && _lockPort == requester) _lockPort = -1; // asking to stop is the explicit "I let go"
    if (!_keyed) return std::nullopt;
    return End(CatTxEnd::Released, nowMs, /*forced=*/false);
}

std::optional<CatTxEnd> CatTxGate::Check(std::int64_t nowMs) {
    if (!_keyed) return std::nullopt;
    if (nowMs - _keyedAtMs > _policy.maxTxMs) return End(CatTxEnd::TimeLimit, nowMs, /*forced=*/true);
    return std::nullopt;
}

std::optional<CatTxEnd> CatTxGate::OnPortGone(int port, std::int64_t nowMs) {
    if (_lockPort == port) _lockPort = -1; // a reconnect starts fresh
    if (_keyed && _owner == port) return End(CatTxEnd::PortGone, nowMs, /*forced=*/false);
    return std::nullopt;
}

std::optional<CatTxEnd> CatTxGate::OnTransmitState(bool transmitting, std::int64_t nowMs) {
    if (!_keyed) return std::nullopt;
    if (transmitting) {
        _sawTransmitting = true;
        return std::nullopt;
    }
    if (_sawTransmitting) return End(CatTxEnd::LocalOverride, nowMs, /*forced=*/true); // the operator/safety ended it
    if (nowMs - _keyedAtMs > _policy.startGraceMs) return End(CatTxEnd::NeverStarted, nowMs, /*forced=*/false);
    return std::nullopt;
}

std::optional<CatTxEnd> CatTxGate::End(CatTxEnd reason, std::int64_t nowMs, bool forced) {
    if (!_keyed) return std::nullopt;
    if (forced) { // the client must stop asserting before it can key again
        _lockPort = _owner;
        _lockLastMs = nowMs;
    }
    _keyed = false;
    _owner = -1;
    _sawTransmitting = false;
    return reason;
}

} // namespace hl2::cat
