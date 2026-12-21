#include "sstv_rx_controller.hpp"

#include <cmath>

namespace hl2::gui {

namespace {
constexpr size_t kMaxQueuedSamples = 48000 * 10; // ten seconds; beyond that the worker is hopelessly behind
}

SstvRxController::SstvRxController() { _thread = std::thread([this] { Loop(); }); }

SstvRxController::~SstvRxController() {
    _stopping.store(true);
    _cv.notify_all();
    if (_thread.joinable()) _thread.join();
}

void SstvRxController::SetEnabled(bool enabled) {
    {
        std::lock_guard lock(_mutex);
        _enabled.store(enabled);
        _queue.clear();
        _queuedSamples = 0;
        _reset = true;
    }
    _cv.notify_one();
}

void SstvRxController::PushAudio(const float* samples, size_t count) {
    if (count == 0 || !_enabled.load(std::memory_order_relaxed)) return;
    {
        std::lock_guard lock(_mutex);
        if (_queuedSamples + count > kMaxQueuedSamples) {
            _queue.clear();
            _queuedSamples = 0;
        }
        _queue.emplace_back(samples, samples + count);
        _queuedSamples += count;
    }
    _cv.notify_one();
}

SstvRxController::Snapshot SstvRxController::Get() const {
    std::lock_guard lock(_shareMutex);
    return _shared;
}

SstvRxController::Diagnostics SstvRxController::GetDiagnostics() const {
    std::lock_guard lock(_diagMutex);
    return _diag;
}

void SstvRxController::Publish(bool force) {
    const int lines = _decoder.LinesDone();
    const long long key = lines + 1000LL * _decoder.PicturesStarted() + (_decoder.Receiving() ? 1000000000LL : 0LL);
    if (!force && key == _publishedLines) return;
    _publishedLines = key;
    std::lock_guard lock(_shareMutex);
    _shared.receiving = _decoder.Receiving();
    _shared.haveImage = !_decoder.Picture().empty();
    _shared.mode = _decoder.Mode();
    _shared.linesDone = lines;
    _shared.width = _shared.haveImage ? _decoder.Width() : 0;
    _shared.height = _shared.haveImage ? _decoder.Height() : 0;
    _shared.picturesStarted = _decoder.PicturesStarted();
    _shared.picturesFinished = _finishedCount;
    _shared.rgb = _decoder.Picture();
}

void SstvRxController::Loop() {
    while (true) {
        std::vector<float> chunk;
        bool reset = false;
        {
            std::unique_lock lock(_mutex);
            _cv.wait(lock, [this] { return _stopping.load() || !_queue.empty() || _reset; });
            if (_stopping.load()) return;
            if (_reset) {
                _reset = false;
                reset = true;
            } else {
                chunk = std::move(_queue.front());
                _queue.pop_front();
                _queuedSamples -= chunk.size();
            }
        }
        if (reset) {
            _decoder.Reset();
            _finishedCount = 0;
            _publishedLines = -1;
            std::lock_guard lock(_shareMutex);
            _shared = Snapshot{};
            std::lock_guard diagLock(_diagMutex);
            _diag = Diagnostics{};
            continue;
        }
        _decoder.Process(chunk.data(), chunk.size());
        {
            double sum = 0.0;
            for (const float v : chunk) sum += static_cast<double>(v) * v;
            const double rms = chunk.empty() ? 0.0 : std::sqrt(sum / static_cast<double>(chunk.size()));
            std::lock_guard diagLock(_diagMutex);
            _diag.levelDb = static_cast<float>(rms > 1e-6 ? 20.0 * std::log10(rms) : -120.0);
            // Silence has no phase change, which the decoder reads as its 1900 Hz mixing tone: show nothing then, not a false header.
            const bool signal = _diag.levelDb > -60.0f;
            _diag.toneHz = signal ? _decoder.LastToneHz() : 0.0f;
            _diag.leaderMs = signal ? _decoder.LeaderMilliseconds() : 0;
            _diag.rejectedHeaders = _decoder.RejectedHeaders();
            _diag.lastRejectedCode = _decoder.LastRejectedCode();
            ++_diag.chunks;
        }
        if (_decoder.TakeFinished()) {
            ++_finishedCount;
            Publish(true);
        } else {
            Publish(false);
        }
    }
}

} // namespace hl2::gui
