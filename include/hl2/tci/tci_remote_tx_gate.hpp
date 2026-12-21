#pragma once

#include <cstdint>
#include <optional>
#include <string>

// Safety gate for TRANSMITTING on behalf of a remote (network) client,
// 2026-09-19. Pure logic with an injected clock, so every rule can be unit
// tested without a radio, a socket or a timer.
//
// The gate never touches the radio. It only answers "may this client key TX
// right now?" and "must the current remote TX end now?". The application acts
// on those answers through the SAME PTT/TUNE controls the operator uses, so the
// app's existing protections (3-minute TX timer, SWR trip, hot-switch locks)
// stay in force underneath it - the gate is an extra layer, never a bypass.
//
// A client may start remote TX only if ALL of these hold:
//   * remote TX is enabled (the operator's master switch; off at every launch);
//   * an access token is configured AND this client presented it (a server open
//     to anyone on the LAN never allows remote TX);
//   * it addresses receiver/transceiver 0;
//   * for PTT, it declares it supplies its own audio (signal source "tci") -
//     without that, TCI transmits from the LOCAL MICROPHONE, i.e. it would
//     broadcast whatever the room microphone hears while nobody is watching;
//   * nobody else (remote or local) is already transmitting.
//
// Once keyed, remote TX ends - and the caller must unkey - when ANY of these:
//   * the client releases it (anyone may ask to stop; stopping is always safe);
//   * heartbeat lost: the owner sent nothing valid for `heartbeatMs`;
//   * time limit: PTT longer than `maxPttMs`, TUNE longer than `maxTuneMs`;
//   * the owning client disconnects;
//   * the policy changes so that remote TX is no longer allowed;
//   * the local operator (or a local safety trip) ends the transmission.
//
// LOCKOUT (found by the end-to-end tests, 2026-09-19): a client keeps a remote TX alive by
// re-sending its TRX/TUNE request. Without more, the request that arrives just after a forced
// end (time limit, lost heartbeat, the operator pressing PTT off) would look like a fresh
// key-down and transmit again at once - defeating every cutoff above. So after any forced
// end that client is LOCKED OUT: its key requests are refused for as long as it keeps making
// them, and it may key again only once it has sent none for `lockoutQuietMs` (or has
// explicitly asked to stop, or reconnected). Other clients are unaffected.
namespace hl2::tci {

enum class RemoteTxKind { Ptt, Tune };

enum class RemoteTxRefusal {
    None,
    Disabled,          // master switch off
    TokenRequired,     // no access token configured
    NotAuthenticated,  // client did not present the token
    WrongReceiver,     // only transceiver 0 can transmit
    NeedTciSource,     // PTT without "tci" would transmit the local microphone
    AlreadyKeyed,      // someone else (or a different mode) is keyed already
    LockedOut,         // this client's last remote TX was just ended by a safety rule; it must stop asserting
};

enum class RemoteTxEnd {
    Released,          // the client asked to stop
    HeartbeatLost,
    TimeLimit,
    ClientDisconnected,
    PolicyChanged,     // switched off / token removed
    LocalOverride,     // the operator or a local safety trip ended it
    NeverStarted,      // the app could not/did not actually key
    ServerStopped,     // the TCI server itself was stopped
};

[[nodiscard]] const char* ToString(RemoteTxRefusal reason);
[[nodiscard]] const char* ToString(RemoteTxEnd reason);

struct RemoteTxPolicy {
    bool enabled = false;         // the operator's master switch
    bool tokenConfigured = false; // is an access token set on the server?
    bool allowNoTokenLocal = false; // testing: local-network apps may transmit without a token (off at every start)
    int maxPttMs = 60'000;
    int maxTuneMs = 10'000;
    int heartbeatMs = 1'500;      // owner must send something valid at least this often
    int startGraceMs = 1'000;     // time allowed for the app to confirm TX actually started
    int lockoutQuietMs = 1'000;   // after a forced end, the client must send NO key request for this long
};

class RemoteTxGate {
public:
    using ClientId = std::uintptr_t;

    struct Decision {
        bool allowed = false;
        RemoteTxRefusal reason = RemoteTxRefusal::None;
    };

    /// Applying a policy that no longer permits remote TX ends a running one.
    /// Limits are clamped to sane minimums so a bad setting can't disable a cutoff.
    std::optional<RemoteTxEnd> SetPolicy(const RemoteTxPolicy& policy, std::int64_t nowMs);
    [[nodiscard]] const RemoteTxPolicy& Policy() const { return _policy; }

    /// A client asks to transmit. Asking again for the same mode while already the owner just
    /// counts as a heartbeat (that is how a client that re-sends TRX/TUNE keeps its TX alive).
    Decision RequestKey(ClientId client, bool authenticated, RemoteTxKind kind, int transceiver, bool tciSource, std::int64_t nowMs);

    /// Anyone may ask to stop. Returns the end reason if that stopped a remote TX. `requester` (if
    /// known) also clears that client's own lockout: asking to stop is the explicit "I let go".
    std::optional<RemoteTxEnd> Release(std::int64_t nowMs, ClientId requester = 0);

    /// The owner sent something valid (any command, or a valid TX audio block).
    void Heartbeat(ClientId client, std::int64_t nowMs);

    /// Call regularly. Returns why remote TX must end now, if it must.
    std::optional<RemoteTxEnd> Check(std::int64_t nowMs);

    std::optional<RemoteTxEnd> OnClientGone(ClientId client, std::int64_t nowMs);

    /// End a running remote TX for an external reason (the application could not key the radio,
    /// the server is stopping...). No-op if nothing is keyed.
    std::optional<RemoteTxEnd> Abort(RemoteTxEnd reason, std::int64_t nowMs) { return End(reason, nowMs); }

    /// Is this client currently locked out after a forced end?
    [[nodiscard]] bool LockedOut(ClientId client, std::int64_t nowMs) const;

    /// The application reports whether the radio is really transmitting. `transmitting == false`
    /// after the start grace period means the operator/safety layer ended it (or it never started).
    std::optional<RemoteTxEnd> OnTransmitState(bool transmitting, std::int64_t nowMs);

    [[nodiscard]] bool Keyed() const { return _keyed; }
    [[nodiscard]] RemoteTxKind Kind() const { return _kind; }
    [[nodiscard]] ClientId Owner() const { return _owner; }
    [[nodiscard]] std::int64_t KeyedAtMs() const { return _keyedAtMs; }
    [[nodiscard]] std::int64_t LastHeartbeatMs() const { return _lastHeartbeatMs; }

private:
    std::optional<RemoteTxEnd> End(RemoteTxEnd reason, std::int64_t nowMs);

    RemoteTxPolicy _policy;
    ClientId _lockClient = 0;          // the client locked out after a forced end (0 = none)
    std::int64_t _lockLastMs = 0;      // when it last tried (or when the lock began)
    bool _keyed = false;
    RemoteTxKind _kind = RemoteTxKind::Ptt;
    ClientId _owner = 0;
    std::int64_t _keyedAtMs = 0;
    std::int64_t _lastHeartbeatMs = 0;
    bool _sawTransmitting = false; // has the app confirmed TX since this key request?
};

} // namespace hl2::tci
