#include "hl2/protocol/tx_safety_timer.hpp"

namespace hl2::protocol {

TxSafetyTimer::TxSafetyTimer(
    std::chrono::milliseconds maxContinuousTx, Clock clock, std::chrono::milliseconds pollInterval)
    : _maxContinuousTx(maxContinuousTx),
      _clock(clock ? std::move(clock) : []() { return std::chrono::steady_clock::now(); }),
      _pollInterval(pollInterval) {
    _pollThread = std::thread([this] { PollLoop(); });
}

TxSafetyTimer::~TxSafetyTimer() {
    _stopping = true;
    {
        std::lock_guard lock(_stopMutex);
        _stopCv.notify_all();
    }
    if (_pollThread.joinable()) _pollThread.join();
}

void TxSafetyTimer::OnTxStarted() {
    std::lock_guard lock(_mutex);
    _txStartedAt = _clock();
    _limitFired = false;
}

void TxSafetyTimer::OnTxStopped() {
    std::lock_guard lock(_mutex);
    _txStartedAt.reset();
    _limitFired = false;
}

bool TxSafetyTimer::HasExceededLimit() const {
    std::lock_guard lock(_mutex);
    return _txStartedAt.has_value() && (_clock() - *_txStartedAt) >= _maxContinuousTx;
}

void TxSafetyTimer::PollLoop() {
    std::unique_lock stopLock(_stopMutex);
    while (!_stopping.load()) {
        _stopCv.wait_for(stopLock, _pollInterval, [this] { return _stopping.load(); });
        if (_stopping.load()) break;

        bool shouldFire = false;
        {
            std::lock_guard lock(_mutex);
            if (_txStartedAt.has_value() && !_limitFired && (_clock() - *_txStartedAt) >= _maxContinuousTx) {
                _limitFired = true;
                shouldFire = true;
            }
        }
        if (shouldFire && _onLimitExceeded) _onLimitExceeded();
    }
}

} // namespace hl2::protocol
