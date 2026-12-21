#include <catch2/catch_test_macros.hpp>

#include "hl2/protocol/swr_trip_monitor.hpp"

using namespace hl2::protocol;

namespace {

// A controllable fake clock - same "injectable clock" testability
// SwrTripMonitor was already built with, ported directly rather than
// relying on real wall-clock sleeps for deterministic tests.
class FakeClock {
public:
    std::chrono::steady_clock::time_point Now() const { return _now; }
    void Advance(std::chrono::milliseconds ms) { _now += ms; }
    SwrTripMonitor::Clock AsClock() {
        return [this]() { return Now(); };
    }

private:
    std::chrono::steady_clock::time_point _now = std::chrono::steady_clock::now();
};

} // namespace

TEST_CASE("SwrTripMonitor never trips with no SWR reading available", "[protocol][tx]") {
    FakeClock clock;
    SwrTripMonitor monitor(clock.AsClock());
    monitor.OnTxStarted(/*isTune=*/false);
    clock.Advance(std::chrono::seconds(10));
    REQUIRE_FALSE(monitor.Evaluate(std::nullopt).has_value());
}

TEST_CASE("SwrTripMonitor never trips before TX has started", "[protocol][tx]") {
    FakeClock clock;
    SwrTripMonitor monitor(clock.AsClock());
    REQUIRE_FALSE(monitor.Evaluate(10.0).has_value()); // absurdly high SWR, but never keyed
}

TEST_CASE("SwrTripMonitor respects the startup grace period", "[protocol][tx]") {
    FakeClock clock;
    SwrTripMonitor monitor(clock.AsClock());
    monitor.OnTxStarted(/*isTune=*/false);

    // Still inside the 300ms MOX grace period - even a high SWR must not trip yet.
    clock.Advance(std::chrono::milliseconds(200));
    REQUIRE_FALSE(monitor.Evaluate(10.0).has_value());
}

TEST_CASE("SwrTripMonitor trips after the sustain window once past grace and above threshold", "[protocol][tx]") {
    FakeClock clock;
    SwrTripMonitor monitor(clock.AsClock());
    monitor.OnTxStarted(/*isTune=*/false);

    clock.Advance(std::chrono::milliseconds(300)); // past grace
    REQUIRE_FALSE(monitor.Evaluate(3.0).has_value()); // above 2.5 threshold, but sustain window just started

    clock.Advance(std::chrono::milliseconds(499));
    REQUIRE_FALSE(monitor.Evaluate(3.0).has_value()); // not sustained long enough yet

    clock.Advance(std::chrono::milliseconds(2));
    auto trip = monitor.Evaluate(3.0);
    REQUIRE(trip.has_value());
    REQUIRE(trip->find("SWR 3.0:1") != std::string::npos);
}

TEST_CASE("SwrTripMonitor does not trip when SWR stays at or below threshold", "[protocol][tx]") {
    FakeClock clock;
    SwrTripMonitor monitor(clock.AsClock());
    monitor.OnTxStarted(/*isTune=*/false);
    clock.Advance(std::chrono::seconds(1));
    REQUIRE_FALSE(monitor.Evaluate(2.5).has_value()); // exactly at threshold, not above
}

TEST_CASE("SwrTripMonitor resets the sustain timer if SWR drops back down", "[protocol][tx]") {
    FakeClock clock;
    SwrTripMonitor monitor(clock.AsClock());
    monitor.OnTxStarted(/*isTune=*/false);
    clock.Advance(std::chrono::milliseconds(300));

    REQUIRE_FALSE(monitor.Evaluate(3.0).has_value());
    clock.Advance(std::chrono::milliseconds(400));
    REQUIRE_FALSE(monitor.Evaluate(1.0).has_value()); // dropped back below threshold - resets

    clock.Advance(std::chrono::milliseconds(500));
    REQUIRE_FALSE(monitor.Evaluate(3.0).has_value()); // sustain window restarted, not enough time yet
}

TEST_CASE("SwrTripMonitor TUN mode uses the looser fixed threshold and longer grace", "[protocol][tx]") {
    FakeClock clock;
    SwrTripMonitor monitor(clock.AsClock());
    monitor.OnTxStarted(/*isTune=*/true);

    clock.Advance(std::chrono::milliseconds(500)); // TUN grace
    REQUIRE_FALSE(monitor.Evaluate(3.0).has_value()); // above MOX's 2.5 but below TUN's 6.0 - never trips

    clock.Advance(std::chrono::milliseconds(600));
    auto trip = monitor.Evaluate(7.0); // above TUN's 6.0
    REQUIRE_FALSE(trip.has_value()); // sustain window just started
}

TEST_CASE("SwrTripMonitor MOX threshold is adjustable at runtime", "[protocol][tx]") {
    FakeClock clock;
    SwrTripMonitor monitor(clock.AsClock());
    monitor.SetSwrTripThresholdMox(1.5);
    REQUIRE(monitor.SwrTripThresholdMoxValue() == 1.5);

    monitor.OnTxStarted(/*isTune=*/false);
    clock.Advance(std::chrono::milliseconds(300));
    REQUIRE_FALSE(monitor.Evaluate(1.6).has_value()); // sustain window starting
    clock.Advance(std::chrono::milliseconds(501));
    REQUIRE(monitor.Evaluate(1.6).has_value()); // above the LOWERED threshold, sustained
}

TEST_CASE("SwrTripMonitor::OnTxStopped clears keyed/trip state", "[protocol][tx]") {
    FakeClock clock;
    SwrTripMonitor monitor(clock.AsClock());
    monitor.OnTxStarted(/*isTune=*/false);
    clock.Advance(std::chrono::seconds(1));
    monitor.OnTxStopped();
    REQUIRE_FALSE(monitor.Evaluate(10.0).has_value()); // not keyed anymore
}
