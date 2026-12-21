#include <catch2/catch_test_macros.hpp>

#include "hl2/cat/cat_tx_gate.hpp"

using hl2::cat::CatTxEnd;
using hl2::cat::CatTxGate;
using hl2::cat::CatTxPolicy;
using hl2::cat::CatTxRefusal;

namespace {

CatTxPolicy On(int maxMs = 10'000) {
    CatTxPolicy p;
    p.allowPtt = true;
    p.maxTxMs = maxMs;
    return p;
}

} // namespace

TEST_CASE("CatTxGate: refuses everything until the master switch is on", "[cat]") {
    CatTxGate gate; // default policy: off
    auto d = gate.RequestKey(0, false, 1000);
    CHECK_FALSE(d.allowed);
    CHECK(d.reason == CatTxRefusal::Disabled);
    CHECK_FALSE(gate.Keyed());

    gate.SetPolicy(On(), 2000);
    CHECK(gate.RequestKey(0, false, 2000).allowed);
    CHECK(gate.Keyed());
    CHECK(gate.Owner() == 0);
}

TEST_CASE("CatTxGate: one transmission at a time", "[cat]") {
    CatTxGate gate;
    gate.SetPolicy(On(), 0);
    CHECK(gate.RequestKey(0, false, 100).allowed);
    auto other = gate.RequestKey(1, false, 200);
    CHECK_FALSE(other.allowed);
    CHECK(other.reason == CatTxRefusal::AlreadyKeyed);
    CHECK(gate.Owner() == 0);
    CHECK(gate.RequestKey(0, false, 300).allowed); // the owner re-asserting is harmless

    // A local transmission (operator PTT / TUNE / remote TX) blocks a fresh CAT key.
    CatTxGate g2;
    g2.SetPolicy(On(), 0);
    auto blocked = g2.RequestKey(0, /*otherTransmitting=*/true, 100);
    CHECK_FALSE(blocked.allowed);
    CHECK(blocked.reason == CatTxRefusal::AlreadyKeyed);
}

TEST_CASE("CatTxGate: RX releases, and any port may release", "[cat]") {
    CatTxGate gate;
    gate.SetPolicy(On(), 0);
    REQUIRE(gate.RequestKey(0, false, 100).allowed);
    auto end = gate.Release(500, /*requester=*/2);
    REQUIRE(end.has_value());
    CHECK(*end == CatTxEnd::Released);
    CHECK_FALSE(gate.Keyed());
    CHECK_FALSE(gate.Release(600).has_value()); // nothing left to release
    // A voluntary release is not a forced end: the same port may key again straight away.
    CHECK(gate.RequestKey(0, false, 700).allowed);
}

TEST_CASE("CatTxGate: the time limit is the dead-man", "[cat]") {
    CatTxGate gate;
    gate.SetPolicy(On(5000), 0);
    REQUIRE(gate.RequestKey(0, false, 1000).allowed);
    CHECK_FALSE(gate.Check(5000).has_value());
    CHECK_FALSE(gate.Check(6000).has_value()); // exactly at the limit is still fine
    auto end = gate.Check(6001);
    REQUIRE(end.has_value());
    CHECK(*end == CatTxEnd::TimeLimit);
    CHECK_FALSE(gate.Keyed());
}

TEST_CASE("CatTxGate: a bad time limit setting cannot disable the cutoff", "[cat]") {
    CatTxGate gate;
    CatTxPolicy p;
    p.allowPtt = true;
    p.maxTxMs = 0; // nonsense
    gate.SetPolicy(p, 0);
    CHECK(gate.Policy().maxTxMs >= 1000);
    p.maxTxMs = 99'999'999;
    gate.SetPolicy(p, 0);
    CHECK(gate.Policy().maxTxMs <= 600'000);
}

TEST_CASE("CatTxGate: after a forced end the port is locked out until it goes quiet", "[cat]") {
    CatTxGate gate;
    gate.SetPolicy(On(1000), 0);
    REQUIRE(gate.RequestKey(1, false, 0).allowed);
    REQUIRE(gate.Check(1500).has_value()); // time limit: forced end at t=1500
    CHECK(gate.LockedOut(1, 1600));

    // The client keeps sending TX; - refused, and each attempt restarts the quiet period.
    CHECK(gate.RequestKey(1, false, 1600).reason == CatTxRefusal::LockedOut);
    CHECK(gate.RequestKey(1, false, 2400).reason == CatTxRefusal::LockedOut);
    CHECK(gate.RequestKey(1, false, 3200).reason == CatTxRefusal::LockedOut);

    // Other ports are unaffected.
    CHECK(gate.RequestKey(0, false, 3300).allowed);
    gate.Release(3400);

    // Port 1 has now been quiet for >1 s since its last attempt.
    CHECK(gate.RequestKey(1, false, 4500).allowed);
}

TEST_CASE("CatTxGate: sending RX clears a lockout", "[cat]") {
    CatTxGate gate;
    gate.SetPolicy(On(1000), 0);
    REQUIRE(gate.RequestKey(1, false, 0).allowed);
    REQUIRE(gate.Check(2000).has_value());
    REQUIRE(gate.LockedOut(1, 2100));
    gate.Release(2100, /*requester=*/1); // explicit "I let go"
    CHECK_FALSE(gate.LockedOut(1, 2100));
    CHECK(gate.RequestKey(1, false, 2200).allowed);
}

TEST_CASE("CatTxGate: the port that keyed closing ends the transmission at once", "[cat]") {
    CatTxGate gate;
    gate.SetPolicy(On(), 0);
    REQUIRE(gate.RequestKey(2, false, 100).allowed);
    CHECK_FALSE(gate.OnPortGone(1, 200).has_value()); // a different port: nothing happens
    CHECK(gate.Keyed());
    auto end = gate.OnPortGone(2, 300);
    REQUIRE(end.has_value());
    CHECK(*end == CatTxEnd::PortGone);
    CHECK_FALSE(gate.Keyed());
}

TEST_CASE("CatTxGate: switching the master switch off ends a running transmission", "[cat]") {
    CatTxGate gate;
    gate.SetPolicy(On(), 0);
    REQUIRE(gate.RequestKey(0, false, 100).allowed);
    CatTxPolicy off = On();
    off.allowPtt = false;
    auto end = gate.SetPolicy(off, 200);
    REQUIRE(end.has_value());
    CHECK(*end == CatTxEnd::PolicyChanged);
    CHECK_FALSE(gate.Keyed());
    CHECK(gate.RequestKey(0, false, 300).reason == CatTxRefusal::Disabled);
}

TEST_CASE("CatTxGate: a local end (operator PTT off, SWR trip) is noticed and locks the client out", "[cat]") {
    CatTxGate gate;
    gate.SetPolicy(On(), 0);
    REQUIRE(gate.RequestKey(0, false, 0).allowed);
    CHECK_FALSE(gate.OnTransmitState(true, 500).has_value()); // the app confirms TX started
    auto end = gate.OnTransmitState(false, 900);              // ...then it stops without CAT asking
    REQUIRE(end.has_value());
    CHECK(*end == CatTxEnd::LocalOverride);
    CHECK(gate.RequestKey(0, false, 1000).reason == CatTxRefusal::LockedOut); // a repeated TX; cannot re-key it
}

TEST_CASE("CatTxGate: a key that never actually started is dropped after the grace period", "[cat]") {
    CatTxGate gate;
    gate.SetPolicy(On(), 0);
    REQUIRE(gate.RequestKey(0, false, 0).allowed);
    CHECK_FALSE(gate.OnTransmitState(false, 500).has_value()); // still within the start grace
    auto end = gate.OnTransmitState(false, 1500);
    REQUIRE(end.has_value());
    CHECK(*end == CatTxEnd::NeverStarted);
    // Not a client fault: no lockout.
    CHECK(gate.RequestKey(0, false, 1600).allowed);
}

TEST_CASE("CatTxGate: the app can abort a key it could not honour", "[cat]") {
    CatTxGate gate;
    gate.SetPolicy(On(), 0);
    REQUIRE(gate.RequestKey(0, false, 0).allowed);
    auto end = gate.Abort(CatTxEnd::NeverStarted, 10);
    REQUIRE(end.has_value());
    CHECK_FALSE(gate.Keyed());
    CHECK_FALSE(gate.Abort(CatTxEnd::NeverStarted, 20).has_value()); // no-op when nothing is keyed
}
