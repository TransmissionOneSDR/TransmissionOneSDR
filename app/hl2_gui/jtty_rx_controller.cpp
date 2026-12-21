#include "jtty_rx_controller.hpp"

namespace hl2::gui {

namespace {
constexpr size_t kMaxQueuedSamples = 48000 * 10; // ten seconds; beyond that the worker is hopelessly behind
}

JttyRxController::JttyRxController(MessageCallback onMessage)
    : _receiver([callback = std::move(onMessage)](const hl2::jtty::MessageEvent& event) {
          if (callback) callback(event);
      }) {
    _thread = std::thread([this] { Loop(); });
}

JttyRxController::~JttyRxController() {
    _stopping.store(true);
    _cv.notify_all();
    if (_thread.joinable()) _thread.join();
}

void JttyRxController::PushAudio(const float* samples, size_t count) {
    if (count == 0) return;
    {
        std::lock_guard lock(_mutex);
        if (_queuedSamples + count > kMaxQueuedSamples) {
            _queue.clear();
            _queuedSamples = 0;
            _resetRequested = true; // a gap in the audio breaks any half-received message
        }
        _queue.emplace_back(samples, samples + count);
        _queuedSamples += count;
    }
    _cv.notify_one();
}

void JttyRxController::Reset() {
    {
        std::lock_guard lock(_mutex);
        _queue.clear();
        _queuedSamples = 0;
        _resetRequested = true;
    }
    _cv.notify_one();
}

void JttyRxController::Loop() {
    while (true) {
        std::vector<float> chunk;
        bool reset = false;
        {
            std::unique_lock lock(_mutex);
            _cv.wait(lock, [this] { return _stopping.load() || !_queue.empty() || _resetRequested; });
            if (_stopping.load()) return;
            reset = _resetRequested;
            _resetRequested = false;
            if (!_queue.empty()) {
                chunk = std::move(_queue.front());
                _queue.pop_front();
                _queuedSamples -= chunk.size();
            }
        }
        if (reset) _receiver.Reset();
        if (!chunk.empty()) {
            _receiver.PushAudio48k(chunk, _clockSeconds);
            _clockSeconds += static_cast<double>(chunk.size()) / 48000.0;
        }
    }
}

} // namespace hl2::gui
