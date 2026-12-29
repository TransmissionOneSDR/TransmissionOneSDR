#include "text_mode_rx_controller.hpp"

namespace hl2::gui {

namespace {
constexpr size_t kMaxQueuedSamples = 48000 * 10; // ten seconds; beyond that the worker is hopelessly behind
constexpr double kIdleSeconds = 3.0;             // silence that ends a line
constexpr size_t kLineBreakChars = 70;           // a long line is cut at the next space
}

TextModeRxController::TextModeRxController(LineCallback onLine) : _onLine(std::move(onLine)), _rtty(48000.0), _psk(48000.0) {
    _thread = std::thread([this] { Loop(); });
}

TextModeRxController::~TextModeRxController() {
    _stopping.store(true);
    _cv.notify_all();
    if (_thread.joinable()) _thread.join();
}

void TextModeRxController::PushAudio(const float* samples, size_t count) {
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

void TextModeRxController::Configure(const TextModeConfig& config) {
    {
        std::lock_guard lock(_mutex);
        _pending = config;
        _enabled.store(config.mode != TextModeConfig::Mode::Off);
        _configChanged = true;
        _queue.clear();
        _queuedSamples = 0;
    }
    _cv.notify_one();
}

TextModeRxController::Status TextModeRxController::CurrentStatus() const {
    Status s;
    s.active = _statusActive.load();
    s.toneHz = _statusTone.load();
    s.snrDb = _statusSnr.load();
    return s;
}

void TextModeRxController::Flush() {
    const auto first = _line.find_first_not_of(" \n");
    if (first != std::string::npos && _onLine) {
        const auto last = _line.find_last_not_of(" \n");
        TextModeLine line;
        line.mode = _config.mode == TextModeConfig::Mode::Psk31 ? _config.pskName : "RTTY";
        line.text = _line.substr(first, last - first + 1);
        line.toneHz = _lineTone;
        line.snrDb = _lineSnr;
        _onLine(line);
    }
    _line.clear();
}

void TextModeRxController::Loop() {
    while (true) {
        std::vector<float> chunk;
        bool reconfigure = false;
        TextModeConfig fresh;
        {
            std::unique_lock lock(_mutex);
            _cv.wait(lock, [this] { return _stopping.load() || !_queue.empty() || _configChanged; });
            if (_stopping.load()) return;
            if (_configChanged) {
                _configChanged = false;
                fresh = _pending;
                reconfigure = true;
            } else if (!_queue.empty()) {
                chunk = std::move(_queue.front());
                _queue.pop_front();
                _queuedSamples -= chunk.size();
            }
        }
        if (reconfigure) {
            Flush();
            _config = fresh;
            _rtty.Configure(fresh.rttyMarkHz, fresh.rttyShiftHz, fresh.rttyBaud, fresh.rttyReverse);
            _rtty.SetAutoTune(fresh.rttyAuto);
            _rtty.Reset();
            _psk.SetBaud(fresh.pskBaud);
            _psk.SetQpsk(fresh.pskQpsk);
            _psk.SetCarrierHz(fresh.pskCarrierHz);
            _psk.SetAutoCarrier(fresh.pskAuto);
            _psk.Reset();
            _clockSeconds = 0.0;
            _lastCharSeconds = 0.0;
            _statusActive.store(false);
            continue;
        }
        if (chunk.empty() || _config.mode == TextModeConfig::Mode::Off) continue;

        std::string text;
        if (_config.mode == TextModeConfig::Mode::Rtty) {
            _rtty.Process(chunk.data(), chunk.size());
            text = _rtty.TakeText();
            _statusActive.store(_rtty.SignalPresent());
            _statusTone.store(_rtty.MarkHz());
            _statusSnr.store(_rtty.SnrDb());
            _lineTone = _rtty.MarkHz();
            _lineSnr = _rtty.SnrDb();
        } else {
            _psk.Process(chunk.data(), chunk.size());
            text = _psk.TakeText();
            _statusActive.store(_psk.Locked());
            _statusTone.store(_psk.CarrierHz());
            _statusSnr.store(_psk.SnrDb());
            _lineTone = _psk.CarrierHz();
            _lineSnr = _psk.SnrDb();
        }
        _clockSeconds += static_cast<double>(chunk.size()) / 48000.0;
        if (!text.empty()) {
            for (char c : text) {
                if (c == '\n') Flush();
                else _line.push_back(c);
            }
            _lastCharSeconds = _clockSeconds;
            if (_line.size() >= kLineBreakChars && _line.back() == ' ') Flush();
        } else if (!_line.empty() && _clockSeconds - _lastCharSeconds >= kIdleSeconds) {
            Flush();
        }
    }
}

} // namespace hl2::gui
