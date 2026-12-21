#include "cw_rx_controller.hpp"

namespace hl2::gui {

namespace {
constexpr size_t kMaxQueuedSamples = 48000 * 10; // ten seconds; beyond that the worker is hopelessly behind
constexpr double kIdleSeconds = 2.5;             // silence that ends a line
constexpr size_t kLineBreakChars = 40;           // a long line is cut at the next word gap
}

CwRxController::CwRxController(LineCallback onLine) : _onLine(std::move(onLine)), _decoder(48000.0) {
    _thread = std::thread([this] { Loop(); });
}

CwRxController::~CwRxController() {
    _stopping.store(true);
    _cv.notify_all();
    if (_thread.joinable()) _thread.join();
}

void CwRxController::PushAudio(const float* samples, size_t count) {
    if (count == 0) return;
    {
        std::lock_guard lock(_mutex);
        if (_queuedSamples + count > kMaxQueuedSamples) {
            _queue.clear();
            _queuedSamples = 0;
            _resetRequested = true;
        }
        _queue.emplace_back(samples, samples + count);
        _queuedSamples += count;
    }
    _cv.notify_one();
}

void CwRxController::Reset() {
    {
        std::lock_guard lock(_mutex);
        _queue.clear();
        _queuedSamples = 0;
        _resetRequested = true;
    }
    _cv.notify_one();
}

CwRxController::Status CwRxController::CurrentStatus() const {
    Status s;
    s.secondsOfAudio = _statusSeconds.load();
    s.signal = _statusSignal.load();
    s.toneHz = _statusTone.load();
    s.snrDb = _statusSnr.load();
    s.wpm = _statusWpm.load();
    s.elements = _statusElements.load();
    return s;
}

void CwRxController::Flush() {
    // Trim the spaces the decoder puts at word gaps; a line of nothing is not worth a row.
    const auto first = _line.find_first_not_of(' ');
    if (first != std::string::npos && _onLine) {
        const auto last = _line.find_last_not_of(' ');
        CwLine line;
        line.text = _line.substr(first, last - first + 1);
        line.toneHz = _toneHz;
        line.snrDb = _snrDb;
        line.wpm = _wpm;
        _onLine(line);
    }
    _line.clear();
}

void CwRxController::Loop() {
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
        if (reset) {
            Flush();
            _decoder.Reset();
            _clockSeconds = 0.0;
            _lastCharSeconds = 0.0;
            _statusSeconds.store(0.0);
            _statusElements.store(0);
        }
        if (chunk.empty()) continue;
        _decoder.Process(chunk.data(), chunk.size());
        _clockSeconds += static_cast<double>(chunk.size()) / 48000.0;
        _statusSeconds.store(_clockSeconds);
        _statusSignal.store(_decoder.SignalPresent());
        _statusTone.store(_decoder.ToneHz());
        _statusSnr.store(_decoder.SnrDb());
        _statusWpm.store(_decoder.Wpm());
        _statusElements.store(_decoder.Elements());
        const std::string text = _decoder.TakeText();
        if (!text.empty()) {
            _line += text;
            _lastCharSeconds = _clockSeconds;
            _toneHz = _decoder.ToneHz();
            _snrDb = _decoder.SnrDb();
            _wpm = _decoder.Wpm();
            if (_line.size() >= kLineBreakChars && _line.back() == ' ') Flush();
        } else if (!_line.empty() && _clockSeconds - _lastCharSeconds >= kIdleSeconds) {
            Flush();
        }
    }
}

} // namespace hl2::gui
