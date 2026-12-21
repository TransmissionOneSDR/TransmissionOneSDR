#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

// A software TX timeout INDEPENDENT of the HL2's own hardware
// watchdog (which only protects against lost connectivity) - this one
// protects against a stuck/forgotten PTT while the connection is
// perfectly healthy. A required second safety layer, not optional.
namespace hl2::protocol {

class TxSafetyTimer {
public:
    using Clock = std::function<std::chrono::steady_clock::time_point()>;
    using LimitExceededCallback = std::function<void()>;

    /// pollInterval defaults to 500ms. The
    /// background poll thread is a redundant safety net - HasExceededLimit()
    /// is always safe to call directly from a UI tick or DSP loop without
    /// waiting for it.
    explicit TxSafetyTimer(
        std::chrono::milliseconds maxContinuousTx, Clock clock = nullptr,
        std::chrono::milliseconds pollInterval = std::chrono::milliseconds(500));
    ~TxSafetyTimer();

    TxSafetyTimer(const TxSafetyTimer&) = delete;
    TxSafetyTimer& operator=(const TxSafetyTimer&) = delete;

    /// Fires once per TX session if maxContinuousTx is exceeded, from the
    /// background poll thread. Set before the first OnTxStarted() call
    /// that should be covered by it.
    void OnLimitExceeded(LimitExceededCallback cb) { _onLimitExceeded = std::move(cb); }

    void OnTxStarted();
    void OnTxStopped();

    /// Pollable check - safe to call from a UI tick or DSP loop without
    /// waiting for the background timer.
    [[nodiscard]] bool HasExceededLimit() const;

private:
    void PollLoop();

    std::chrono::milliseconds _maxContinuousTx;
    Clock _clock;
    std::chrono::milliseconds _pollInterval;
    LimitExceededCallback _onLimitExceeded;

    mutable std::mutex _mutex;
    std::optional<std::chrono::steady_clock::time_point> _txStartedAt;
    bool _limitFired = false;

    std::thread _pollThread;
    std::condition_variable _stopCv;
    std::mutex _stopMutex;
    std::atomic<bool> _stopping{false};
};

} // namespace hl2::protocol
