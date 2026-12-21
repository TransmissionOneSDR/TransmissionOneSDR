#include "cw_skimmer_controller.hpp"

#include <cmath>

namespace hl2::gui {

namespace {
constexpr size_t kMaxQueuedSamples = 192000 * 4; // four seconds; beyond that the worker is hopelessly behind
}

CwSkimmerController::CwSkimmerController(LineCallback onLine) : _onLine(std::move(onLine)), _skimmer(192000.0) {
    _thread = std::thread([this] { Loop(); });
}

CwSkimmerController::~CwSkimmerController() {
    _stopping.store(true);
    _cv.notify_all();
    if (_thread.joinable()) _thread.join();
}

void CwSkimmerController::PushIq(const float* i, const float* q, size_t count) {
    if (count == 0) return;
    {
        std::lock_guard lock(_mutex);
        if (_queuedSamples + count > kMaxQueuedSamples) {
            _queue.clear();
            _queuedSamples = 0;
            _resetRequested = true;
        }
        _queue.push_back({std::vector<float>(i, i + count), std::vector<float>(q, q + count)});
        _queuedSamples += count;
    }
    _cv.notify_one();
}

void CwSkimmerController::SetCenterHz(double hz) {
    const double before = _centerHz.exchange(hz);
    if (std::abs(before - hz) >= 1.0) Reset();
}

void CwSkimmerController::Reset() {
    {
        std::lock_guard lock(_mutex);
        _queue.clear();
        _queuedSamples = 0;
        _resetRequested = true;
    }
    _cv.notify_one();
}

void CwSkimmerController::Loop() {
    while (true) {
        Chunk chunk;
        bool reset = false;
        {
            std::unique_lock lock(_mutex);
            _cv.wait(lock, [this] { return _stopping.load() || _resetRequested || !_queue.empty(); });
            if (_stopping.load()) return;
            reset = _resetRequested;
            _resetRequested = false;
            if (!reset && !_queue.empty()) {
                chunk = std::move(_queue.front());
                _queue.pop_front();
                _queuedSamples -= chunk.i.size();
            }
        }
        if (reset) {
            _skimmer.Reset();
            _active.store(0, std::memory_order_relaxed);
            continue;
        }
        if (chunk.i.empty()) continue;
        _skimmer.Process(chunk.i.data(), chunk.q.data(), chunk.i.size());
        _active.store(_skimmer.ActiveChannels(), std::memory_order_relaxed);
        const auto lines = _skimmer.TakeLines();
        if (_onLine) {
            const double center = _centerHz.load();
            for (const auto& line : lines) _onLine(line, center);
        }
    }
}

} // namespace hl2::gui
