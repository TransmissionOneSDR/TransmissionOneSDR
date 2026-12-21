#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <mutex>

#include "hl2/protocol/tx_safety_timer.hpp"

using namespace hl2::protocol;

namespace {

// Thread-safe controllable fake clock - TxSafetyTimer's background poll
// thread genuinely reads this concurrently with the test thread advancing
// it, unlike SwrTripMonitor's tests (which never touch a background
// thread) - needs real synchronization, not just a plain field.
class FakeClock {
public:
    std::chrono::steady_clock::time_point Now() const {
        std::lock_guard lock(_mutex);
        return _now;
    }
    void Advance(std::chrono::milliseconds ms) {
        std::lock_guard lock(_mutex);
        _now += ms;
    }
    TxSafetyTimer::Clock AsClock() {
        return [this]() { return Now(); };
    }

private:
    mutable std::mutex _mutex;
    std::chrono::steady_clock::time_point _now = std::chrono::steady_clock::now();
};

} // namespace

TEST_CASE("TxSafetyTimer::HasExceededLimit is false before TX starts", "[protocol][tx]") {
    FakeClock clock;
    TxSafetyTimer timer(std::chrono::minutes(3), clock.AsClock());
    REQUIRE_FALSE(timer.HasExceededLimit());
}

TEST_CASE("TxSafetyTimer::HasExceededLimit is false while under the limit", "[protocol][tx]") {
    FakeClock clock;
    TxSafetyTimer timer(std::chrono::minutes(3), clock.AsClock());
    timer.OnTxStarted();
    clock.Advance(std::chrono::minutes(2));
    REQUIRE_FALSE(timer.HasExceededLimit());
}

TEST_CASE("TxSafetyTimer::HasExceededLimit is true once the limit is reached", "[protocol][tx]") {
    FakeClock clock;
    TxSafetyTimer timer(std::chrono::minutes(3), clock.AsClock());
    timer.OnTxStarted();
    clock.Advance(std::chrono::minutes(3));
    REQUIRE(timer.HasExceededLimit());
}

TEST_CASE("TxSafetyTimer::OnTxStopped resets the limit check", "[protocol][tx]") {
    FakeClock clock;
    TxSafetyTimer timer(std::chrono::minutes(3), clock.AsClock());
    timer.OnTxStarted();
    clock.Advance(std::chrono::minutes(5));
    REQUIRE(timer.HasExceededLimit());

    timer.OnTxStopped();
    REQUIRE_FALSE(timer.HasExceededLimit());
}

TEST_CASE("TxSafetyTimer's background poll thread genuinely invokes the callback", "[protocol][tx]") {
    FakeClock clock;
    // Short real limit/poll interval - this test uses genuine wall-clock
    // sleeps (unlike the pollable-check tests above) specifically to prove
    // the BACKGROUND THREAD path fires, not just HasExceededLimit()'s own
    // synchronous logic.
    TxSafetyTimer timer(std::chrono::milliseconds(50), clock.AsClock(), std::chrono::milliseconds(20));

    std::atomic<int> fireCount{0};
    timer.OnLimitExceeded([&] { fireCount++; });

    timer.OnTxStarted();
    clock.Advance(std::chrono::milliseconds(100)); // logically past the limit

    // Give the real background poll thread genuine wall-clock time to wake
    // up (20ms interval) and observe the fake clock's advance.
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    REQUIRE(fireCount.load() == 1); // fires exactly once per TX session, not repeatedly
}
