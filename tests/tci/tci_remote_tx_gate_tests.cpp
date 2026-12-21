#include <functional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "hl2/tci/tci_remote_tx_gate.hpp"

using namespace hl2::tci;
using Gate = RemoteTxGate;

namespace {
constexpr Gate::ClientId kPhone = 0x1001;
constexpr Gate::ClientId kOther = 0x2002;

RemoteTxPolicy Armed() {
    RemoteTxPolicy p;
    p.enabled = true;
    p.tokenConfigured = true;
    p.maxPttMs = 60'000;
    p.maxTuneMs = 10'000;
    p.heartbeatMs = 1'500;
    p.startGraceMs = 1'000;
    return p;
}

Gate ArmedGate() {
    Gate g;
    g.SetPolicy(Armed(), 0);
    return g;
}

// A phone that is authenticated, addresses transceiver 0, and names signal source tci.
Gate::Decision KeyPtt(Gate& g, std::int64_t now, Gate::ClientId who = kPhone) {
    return g.RequestKey(who, /*authenticated=*/true, RemoteTxKind::Ptt, 0, /*tciSource=*/true, now);
}
Gate::Decision KeyTune(Gate& g, std::int64_t now, Gate::ClientId who = kPhone) {
    return g.RequestKey(who, true, RemoteTxKind::Tune, 0, /*tciSource=*/false, now);
}
} // namespace

TEST_CASE("Remote TX is refused by default: a fresh gate has the master switch OFF", "[tci][txsafety]") {
    Gate g;
    const auto d = g.RequestKey(kPhone, true, RemoteTxKind::Ptt, 0, true, 0);
    REQUIRE_FALSE(d.allowed);
    REQUIRE(d.reason == RemoteTxRefusal::Disabled);
    REQUIRE_FALSE(g.Keyed());
    REQUIRE_FALSE(g.Policy().enabled);
}

TEST_CASE("Remote TX needs a token configured, even from an authenticated client", "[tci][txsafety]") {
    Gate g;
    RemoteTxPolicy p = Armed();
    p.tokenConfigured = false; // server is open to anyone on the LAN
    g.SetPolicy(p, 0);
    const auto d = g.RequestKey(kPhone, /*authenticated=*/true, RemoteTxKind::Ptt, 0, true, 0);
    REQUIRE_FALSE(d.allowed);
    REQUIRE(d.reason == RemoteTxRefusal::TokenRequired);
}

TEST_CASE("Remote TX needs the client to have presented the token", "[tci][txsafety]") {
    auto g = ArmedGate();
    const auto d = g.RequestKey(kPhone, /*authenticated=*/false, RemoteTxKind::Ptt, 0, true, 0);
    REQUIRE_FALSE(d.allowed);
    REQUIRE(d.reason == RemoteTxRefusal::NotAuthenticated);
    REQUIRE_FALSE(g.Keyed());
}

TEST_CASE("Only transceiver 0 can transmit", "[tci][txsafety]") {
    auto g = ArmedGate();
    for (int trx : {1, 2, -1, 99}) {
        const auto d = g.RequestKey(kPhone, true, RemoteTxKind::Ptt, trx, true, 0);
        REQUIRE_FALSE(d.allowed);
        REQUIRE(d.reason == RemoteTxRefusal::WrongReceiver);
    }
    REQUIRE_FALSE(g.Keyed());
}

TEST_CASE("PTT without signal source tci is refused so the room microphone is never transmitted", "[tci][txsafety]") {
    auto g = ArmedGate();
    const auto d = g.RequestKey(kPhone, true, RemoteTxKind::Ptt, 0, /*tciSource=*/false, 0);
    REQUIRE_FALSE(d.allowed);
    REQUIRE(d.reason == RemoteTxRefusal::NeedTciSource);
    REQUIRE_FALSE(g.Keyed());
    // TUNE carries no audio, so it does not need a source.
    REQUIRE(KeyTune(g, 10).allowed);
}

TEST_CASE("A fully qualified client keys PTT and becomes the owner", "[tci][txsafety]") {
    auto g = ArmedGate();
    const auto d = KeyPtt(g, 500);
    REQUIRE(d.allowed);
    REQUIRE(d.reason == RemoteTxRefusal::None);
    REQUIRE(g.Keyed());
    REQUIRE(g.Kind() == RemoteTxKind::Ptt);
    REQUIRE(g.Owner() == kPhone);
    REQUIRE(g.KeyedAtMs() == 500);
    REQUIRE(g.LastHeartbeatMs() == 500);
}

TEST_CASE("A second client cannot take over, and the owner cannot switch mode without releasing", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    const auto other = KeyPtt(g, 100, kOther);
    REQUIRE_FALSE(other.allowed);
    REQUIRE(other.reason == RemoteTxRefusal::AlreadyKeyed);
    const auto tune = KeyTune(g, 100, kPhone); // same client, different mode
    REQUIRE_FALSE(tune.allowed);
    REQUIRE(tune.reason == RemoteTxRefusal::AlreadyKeyed);
    REQUIRE(g.Owner() == kPhone);
    REQUIRE(g.Kind() == RemoteTxKind::Ptt);
}

TEST_CASE("The owner repeating its request is a heartbeat and does not restart the time limit", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE(KeyPtt(g, 1'000).allowed);   // repeat
    REQUIRE(g.LastHeartbeatMs() == 1'000);
    REQUIRE(g.KeyedAtMs() == 0);         // the time limit still counts from the original key-down
}

TEST_CASE("Heartbeat: exactly at the limit is alive, one millisecond past is dead", "[tci][txsafety]") {
    auto g = ArmedGate(); // heartbeat 1500 ms
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE_FALSE(g.Check(1'500).has_value());
    const auto end = g.Check(1'501);
    REQUIRE(end.has_value());
    REQUIRE(*end == RemoteTxEnd::HeartbeatLost);
    REQUIRE_FALSE(g.Keyed());
}

TEST_CASE("Heartbeats from the owner keep TX alive; heartbeats from anyone else do not", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    g.Heartbeat(kPhone, 1'000);
    REQUIRE_FALSE(g.Check(2'400).has_value()); // 1000 + 1500 = 2500 deadline
    g.Heartbeat(kOther, 2'400);                // a bystander cannot keep the owner's TX alive
    const auto end = g.Check(2'600);
    REQUIRE(end.has_value());
    REQUIRE(*end == RemoteTxEnd::HeartbeatLost);
}

TEST_CASE("PTT time limit ends TX even with a perfect heartbeat", "[tci][txsafety]") {
    auto g = ArmedGate(); // 60 s
    REQUIRE(KeyPtt(g, 0).allowed);
    std::int64_t t = 0;
    while (t < 60'000) {
        t += 1'000;
        g.Heartbeat(kPhone, t);
        REQUIRE_FALSE(g.Check(t).has_value()); // up to and including exactly 60 s
    }
    g.Heartbeat(kPhone, 60'500);
    const auto end = g.Check(60'001);
    REQUIRE(end.has_value());
    REQUIRE(*end == RemoteTxEnd::TimeLimit);
}

TEST_CASE("TUNE has its own, shorter time limit", "[tci][txsafety]") {
    auto g = ArmedGate(); // TUNE 10 s
    REQUIRE(KeyTune(g, 0).allowed);
    for (std::int64_t t = 1'000; t <= 10'000; t += 1'000) {
        g.Heartbeat(kPhone, t);
        REQUIRE_FALSE(g.Check(t).has_value());
    }
    g.Heartbeat(kPhone, 10'400);
    const auto end = g.Check(10'001);
    REQUIRE(end.has_value());
    REQUIRE(*end == RemoteTxEnd::TimeLimit);
}

TEST_CASE("Anyone can release, and release is a no-op when nothing is keyed", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE_FALSE(g.Release(0).has_value());
    REQUIRE(KeyPtt(g, 0).allowed);
    const auto end = g.Release(100); // e.g. a different client asking to stop
    REQUIRE(end.has_value());
    REQUIRE(*end == RemoteTxEnd::Released);
    REQUIRE_FALSE(g.Keyed());
    REQUIRE_FALSE(g.Release(200).has_value());
}

TEST_CASE("The owner disconnecting ends TX; another client disconnecting does not", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE_FALSE(g.OnClientGone(kOther, 0).has_value());
    REQUIRE(g.Keyed());
    const auto end = g.OnClientGone(kPhone, 0);
    REQUIRE(end.has_value());
    REQUIRE(*end == RemoteTxEnd::ClientDisconnected);
    REQUIRE_FALSE(g.Keyed());
}

TEST_CASE("Switching remote TX off, or removing the token, ends a running remote TX at once", "[tci][txsafety]") {
    {
        auto g = ArmedGate();
        REQUIRE(KeyPtt(g, 0).allowed);
        RemoteTxPolicy p = Armed();
        p.enabled = false;
        const auto end = g.SetPolicy(p, 10);
        REQUIRE(end.has_value());
        REQUIRE(*end == RemoteTxEnd::PolicyChanged);
        REQUIRE_FALSE(g.Keyed());
    }
    {
        auto g = ArmedGate();
        REQUIRE(KeyTune(g, 0).allowed);
        RemoteTxPolicy p = Armed();
        p.tokenConfigured = false;
        const auto end = g.SetPolicy(p, 10);
        REQUIRE(end.has_value());
        REQUIRE(*end == RemoteTxEnd::PolicyChanged);
    }
}

TEST_CASE("Changing a limit while keyed does not end TX, and the new limit applies", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    RemoteTxPolicy p = Armed();
    p.maxPttMs = 5'000;
    REQUIRE_FALSE(g.SetPolicy(p, 100).has_value());
    REQUIRE(g.Keyed());
    g.Heartbeat(kPhone, 4'900);
    REQUIRE_FALSE(g.Check(4'900).has_value());
    g.Heartbeat(kPhone, 5'100);
    const auto end = g.Check(5'001);
    REQUIRE(end.has_value());
    REQUIRE(*end == RemoteTxEnd::TimeLimit);
}

TEST_CASE("Limits cannot be configured out of existence", "[tci][txsafety]") {
    Gate g;
    RemoteTxPolicy p = Armed();
    p.maxPttMs = 0;
    p.maxTuneMs = -5;
    p.heartbeatMs = 0;
    p.startGraceMs = -1;
    g.SetPolicy(p, 0);
    REQUIRE(g.Policy().maxPttMs >= 1'000);
    REQUIRE(g.Policy().maxTuneMs >= 1'000);
    REQUIRE(g.Policy().heartbeatMs >= 250);
    REQUIRE(g.Policy().startGraceMs >= 250);
    // ...and they actually bite: with the clamped heartbeat, silence for 2 s ends it.
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE(g.Check(2'000).has_value());
}

TEST_CASE("If the application never actually starts transmitting, the gate lets go after the grace period", "[tci][txsafety]") {
    auto g = ArmedGate(); // grace 1000 ms
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE_FALSE(g.OnTransmitState(false, 500).has_value());   // still starting up
    g.Heartbeat(kPhone, 900);
    const auto end = g.OnTransmitState(false, 1'001);           // grace over, radio never keyed
    REQUIRE(end.has_value());
    REQUIRE(*end == RemoteTxEnd::NeverStarted);
    REQUIRE_FALSE(g.Keyed());
}

TEST_CASE("If TX was running and then stops, a local operator or safety trip overrode it", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE_FALSE(g.OnTransmitState(true, 200).has_value());  // radio confirmed keyed
    REQUIRE_FALSE(g.OnTransmitState(true, 400).has_value());
    const auto end = g.OnTransmitState(false, 600);           // ...and now it is off, well inside the grace window
    REQUIRE(end.has_value());
    REQUIRE(*end == RemoteTxEnd::LocalOverride);
    REQUIRE_FALSE(g.Keyed());
}

TEST_CASE("OnTransmitState does nothing when no remote TX is active", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE_FALSE(g.OnTransmitState(false, 0).has_value());
    REQUIRE_FALSE(g.OnTransmitState(true, 0).has_value()); // a LOCAL transmission is none of the gate's business
    REQUIRE_FALSE(g.Keyed());
}

TEST_CASE("After any end the gate is clean and another client can key", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE(g.Check(5'000).has_value()); // heartbeat lost
    REQUIRE_FALSE(g.Keyed());
    const auto again = KeyPtt(g, 6'000, kOther);
    REQUIRE(again.allowed);
    REQUIRE(g.Owner() == kOther);
    REQUIRE(g.KeyedAtMs() == 6'000); // a fresh time limit, not inherited
}

TEST_CASE("Check on an idle gate never ends anything", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE_FALSE(g.Check(0).has_value());
    REQUIRE_FALSE(g.Check(1'000'000).has_value());
}

TEST_CASE("Refusal and end reasons all have readable text", "[tci][txsafety]") {
    for (auto r : {RemoteTxRefusal::Disabled, RemoteTxRefusal::TokenRequired, RemoteTxRefusal::NotAuthenticated,
                   RemoteTxRefusal::WrongReceiver, RemoteTxRefusal::NeedTciSource, RemoteTxRefusal::AlreadyKeyed}) {
        REQUIRE(std::string(ToString(r)).size() > 5);
    }
    for (auto r : {RemoteTxEnd::Released, RemoteTxEnd::HeartbeatLost, RemoteTxEnd::TimeLimit, RemoteTxEnd::ClientDisconnected,
                   RemoteTxEnd::PolicyChanged, RemoteTxEnd::LocalOverride, RemoteTxEnd::NeverStarted}) {
        REQUIRE(std::string(ToString(r)).size() > 5);
    }
}

TEST_CASE("Abort ends a running remote TX for an external reason, and is a no-op otherwise", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE_FALSE(g.Abort(RemoteTxEnd::ServerStopped, 0).has_value()); // nothing keyed
    REQUIRE(KeyPtt(g, 0).allowed);
    const auto end = g.Abort(RemoteTxEnd::NeverStarted, 0);
    REQUIRE(end.has_value());
    REQUIRE(*end == RemoteTxEnd::NeverStarted);
    REQUIRE_FALSE(g.Keyed());
    REQUIRE(std::string(ToString(RemoteTxEnd::ServerStopped)).size() > 5);
}

// ------------------------------------------------------------------ lockout after a forced end

TEST_CASE("After the time limit the client cannot simply re-assert its way straight back on the air", "[tci][txsafety]") {
    auto g = ArmedGate(); // PTT limit 60 s, quiet period 1000 ms
    REQUIRE(KeyPtt(g, 0).allowed);
    g.Heartbeat(kPhone, 60'400);
    REQUIRE(g.Check(60'500).has_value()); // TimeLimit
    // The phone's next heartbeat-style re-assert arrives 5 ms later: it must NOT re-key.
    const auto again = KeyPtt(g, 60'505);
    REQUIRE_FALSE(again.allowed);
    REQUIRE(again.reason == RemoteTxRefusal::LockedOut);
    REQUIRE_FALSE(g.Keyed());
}

TEST_CASE("A client that keeps hammering stays locked out; each attempt restarts the quiet period", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE(g.Check(2'000).has_value()); // heartbeat lost at t=2000
    for (std::int64_t t = 2'500; t <= 20'000; t += 500) { // re-asserting every 500 ms for 18 s
        const auto d = KeyPtt(g, t);
        REQUIRE_FALSE(d.allowed);
        REQUIRE(d.reason == RemoteTxRefusal::LockedOut);
    }
    REQUIRE_FALSE(g.Keyed());
}

TEST_CASE("Once the client has gone quiet for the quiet period it may key again", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE(g.Check(2'000).has_value());               // lock starts at t=2000
    REQUIRE_FALSE(KeyPtt(g, 2'500).allowed);           // attempt at 2500 restarts the quiet period
    REQUIRE_FALSE(KeyPtt(g, 3'499).allowed);           // 999 ms since the last attempt: still locked
    REQUIRE_FALSE(KeyPtt(g, 4'400).allowed);           // 901 ms since 3499: still locked
    const auto ok = KeyPtt(g, 5'401);                  // 1001 ms of silence since 4400
    REQUIRE(ok.allowed);
    REQUIRE(g.Keyed());
    REQUIRE(g.KeyedAtMs() == 5'401);                   // and it gets a fresh time limit
}

TEST_CASE("A client's own release clears its lockout", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE(g.Check(2'000).has_value());
    REQUIRE_FALSE(KeyPtt(g, 2'100).allowed);
    g.Release(2'200, kPhone);                          // the user let go of the button
    REQUIRE(KeyPtt(g, 2'300).allowed);                 // ...and pressing it again works straight away
}

TEST_CASE("Someone else's release does not clear a client's lockout", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE(g.Check(2'000).has_value());
    g.Release(2'100, kOther);
    REQUIRE_FALSE(KeyPtt(g, 2'200).allowed);
}

TEST_CASE("The lockout applies only to the client that was ended, not to others", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE(g.Check(2'000).has_value());
    REQUIRE_FALSE(KeyPtt(g, 2'100, kPhone).allowed);
    REQUIRE(KeyPtt(g, 2'100, kOther).allowed);         // a different client is a different decision
}

TEST_CASE("Every forced end locks the client out; a voluntary release or a disconnect does not", "[tci][txsafety]") {
    struct Case { const char* name; std::function<void(Gate&)> end; bool locks; std::int64_t endMs; };
    const std::vector<Case> cases = {
        {"time limit",       [](Gate& g) { g.Heartbeat(kPhone, 60'400); g.Check(60'500); }, true, 60'500},
        {"heartbeat lost",   [](Gate& g) { g.Check(5'000); }, true, 5'000},
        {"local override",   [](Gate& g) { g.OnTransmitState(true, 100); g.OnTransmitState(false, 200); }, true, 200},
        {"never started",    [](Gate& g) { g.OnTransmitState(false, 2'000); }, true, 2'000},
        {"switched off",     [](Gate& g) { RemoteTxPolicy p = Armed(); p.enabled = false; g.SetPolicy(p, 100); g.SetPolicy(Armed(), 150); }, true, 100},
        {"client released",  [](Gate& g) { g.Release(100, kPhone); }, false, 100},
        {"client vanished",  [](Gate& g) { g.OnClientGone(kPhone, 100); }, false, 100},
        {"server stopped",   [](Gate& g) { g.Abort(RemoteTxEnd::ServerStopped, 100); }, false, 100},
    };
    for (const auto& c : cases) {
        INFO(c.name);
        auto g = ArmedGate();
        REQUIRE(KeyPtt(g, 0).allowed);
        c.end(g);
        REQUIRE_FALSE(g.Keyed());
        const auto d = KeyPtt(g, c.endMs + 100); // a moment after the end, inside the quiet period
        if (c.locks) { REQUIRE_FALSE(d.allowed); REQUIRE(d.reason == RemoteTxRefusal::LockedOut); }
        else         { REQUIRE(d.allowed); }
    }
}

TEST_CASE("A locked-out client is refused with the lockout reason only if it would otherwise have been allowed", "[tci][txsafety]") {
    auto g = ArmedGate();
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE(g.Check(2'000).has_value());
    // Missing tci source is reported as itself, not hidden behind the lockout (and does not extend it).
    const auto noTci = g.RequestKey(kPhone, true, RemoteTxKind::Ptt, 0, /*tciSource=*/false, 2'100);
    REQUIRE(noTci.reason == RemoteTxRefusal::NeedTciSource);
    REQUIRE(std::string(ToString(RemoteTxRefusal::LockedOut)).size() > 5);
}

TEST_CASE("The lockout quiet period cannot be configured to zero", "[tci][txsafety]") {
    Gate g;
    RemoteTxPolicy p = Armed();
    p.lockoutQuietMs = 0;
    g.SetPolicy(p, 0);
    REQUIRE(g.Policy().lockoutQuietMs >= 250);
    REQUIRE(KeyPtt(g, 0).allowed);
    REQUIRE(g.Check(5'000).has_value());
    REQUIRE_FALSE(KeyPtt(g, 5'100).allowed); // still locked at 100 ms
}
