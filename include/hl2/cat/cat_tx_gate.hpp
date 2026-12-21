#pragma once

#include <cstdint>
#include <optional>

// Safety gate for TRANSMITTING on behalf of a CAT client (TX;/RX; from a logger, digital-mode program, amp or
// tuner), 2026-09-21 (CAT stage 2). Pure logic with an injected clock, so every rule is unit tested without a radio,
// a serial port or a timer - same shape as the remote-TX gate (hl2::tci::RemoteTxGate).
//
// The gate never touches the radio. It only answers "may this CAT port key TX right now?" and "must the current CAT
// transmission end now?". The application acts on those answers through the SAME PTT control the operator uses, so
// the app's own protections (3-minute TX timer, SWR trip, hot-switch locks) stay in force underneath - the gate is an
// extra layer, never a bypass.
//
// A CAT port may start TX only if ALL of these hold:
//   * "Allow CAT PTT" is switched on - the operator's master switch, OFF at every launch;
//   * nobody else (another CAT port, or the local operator / TUNE / remote TX) is already transmitting.
// Once keyed, CAT TX ends - and the caller must unkey - when ANY of these:
//   * the client sends RX; (anyone may ask to stop; stopping is always safe);
//   * the time limit: CAT clients send no heartbeat, so a fixed maximum transmit time is the dead-man;
//   * the port that keyed it closes, errors or is reconfigured (a crashed client or an unplugged adapter);
//   * the master switch is turned off;
//   * the local operator (or a local safety trip) ends the transmission.
// LOCKOUT: a client that keeps re-sending TX; would otherwise re-key the instant a forced end lets go. After any forced
// end that port is LOCKED OUT: its key requests are refused for as long as it keeps making them, and it may key again
// only once it has sent none for `lockoutQuietMs` (or asked to stop, or reconnected).
namespace hl2::cat {

enum class CatTxRefusal {
    None,
    Disabled,     // "Allow CAT PTT" is off
    AlreadyKeyed, // someone else is already transmitting
    LockedOut,    // this port's last CAT TX was just ended by a safety rule; it must stop asserting
};

enum class CatTxEnd {
    Released,      // the client sent RX;
    TimeLimit,
    PortGone,      // the port closed / errored / was reconfigured
    PolicyChanged, // the master switch went off
    LocalOverride, // the operator or a local safety trip ended it
    NeverStarted,  // the app could not / did not actually key
};

[[nodiscard]] const char* ToString(CatTxRefusal reason);
[[nodiscard]] const char* ToString(CatTxEnd reason);

struct CatTxPolicy {
    bool allowPtt = false;       // the operator's master switch
    int maxTxMs = 120'000;       // dead-man: longest a CAT client may hold the transmitter
    int startGraceMs = 1'000;    // time allowed for the app to confirm TX actually started
    int lockoutQuietMs = 1'000;  // after a forced end, the port must send NO key request for this long
};

class CatTxGate {
public:
    struct Decision {
        bool allowed = false;
        CatTxRefusal reason = CatTxRefusal::None;
    };

    /// Turning the switch off ends a running CAT TX. The time limit is clamped to 1..600 s so a bad setting cannot
    /// disable the cutoff.
    std::optional<CatTxEnd> SetPolicy(const CatTxPolicy& policy, std::int64_t nowMs);
    [[nodiscard]] const CatTxPolicy& Policy() const { return _policy; }

    /// A CAT port (index 0..2) asks to transmit. Asking again while it is already the owner is harmless.
    /// `otherTransmitting` = the radio is keyed by something that is not this gate (local PTT/TUNE/two-tone/remote).
    Decision RequestKey(int port, bool otherTransmitting, std::int64_t nowMs);

    /// Anyone may ask to stop. Returns the end reason if that stopped a CAT TX. `requester` (>= 0) also clears that
    /// port's own lockout: sending RX; is the explicit "I let go".
    std::optional<CatTxEnd> Release(std::int64_t nowMs, int requester = -1);

    /// Call regularly. Returns why CAT TX must end now, if it must (time limit).
    std::optional<CatTxEnd> Check(std::int64_t nowMs);

    /// The owning port closed / errored / was reconfigured. Also forgets a lockout for a port that reconnected.
    std::optional<CatTxEnd> OnPortGone(int port, std::int64_t nowMs);

    /// End a running CAT TX for an external reason (the application could not key the radio...).
    std::optional<CatTxEnd> Abort(CatTxEnd reason, std::int64_t nowMs) { return End(reason, nowMs, /*forced=*/false); }

    /// The application reports whether the radio is really transmitting. `false` after the start grace period means
    /// the operator / safety layer ended it (or it never started).
    std::optional<CatTxEnd> OnTransmitState(bool transmitting, std::int64_t nowMs);

    [[nodiscard]] bool LockedOut(int port, std::int64_t nowMs) const;
    [[nodiscard]] bool Keyed() const { return _keyed; }
    [[nodiscard]] int Owner() const { return _owner; }
    [[nodiscard]] std::int64_t KeyedAtMs() const { return _keyedAtMs; }

private:
    std::optional<CatTxEnd> End(CatTxEnd reason, std::int64_t nowMs, bool forced);

    CatTxPolicy _policy;
    int _lockPort = -1;           // the port locked out after a forced end (-1 = none)
    std::int64_t _lockLastMs = 0; // when it last tried (or when the lock began)
    bool _keyed = false;
    int _owner = -1;
    std::int64_t _keyedAtMs = 0;
    bool _sawTransmitting = false; // has the app confirmed TX since this key request?
};

} // namespace hl2::cat
