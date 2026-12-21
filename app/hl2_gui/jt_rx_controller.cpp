#include "jt_rx_controller.hpp"

#include <chrono>
#include <cmath>
#include <span>

namespace hl2::gui {

namespace {
int64_t SlotStart(int64_t epochSeconds) { return (epochSeconds / 60) * 60; }
}

JtRxController::JtRxController(int inputSampleRateHz, int mode) : _mode(mode), _resampler(inputSampleRateHz, kDecodeSampleRateHz) {
    _thread = std::thread([this] { RxLoop(); });
}

JtRxController::~JtRxController() {
    _stopping.store(true);
    _queueCv.notify_all();
    if (_thread.joinable()) _thread.join();
}

void JtRxController::PushAudio(const float* samples, size_t count) {
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    PushAudio(samples, count, now);
}

void JtRxController::PushAudio(const float* samples, size_t count, int64_t nowEpochMillis) {
    const int64_t nowSlot = SlotStart(nowEpochMillis / 1000);
    std::vector<float> resampled;
    _resampler.Process(std::span<const float>(samples, count), resampled);

    CompletedSlot finished;
    bool haveFinished = false;
    {
        std::lock_guard lock(_bufferMutex);
        if (_currentSlotEpochSeconds < 0) {
            _currentSlotEpochSeconds = nowSlot;
            _slotDialMhz = _dialMhz.load();
        } else if (nowSlot != _currentSlotEpochSeconds) {
            if (!_discardCurrentSlot && !_slotBuffer.empty()) {
                finished = CompletedSlot{_currentSlotEpochSeconds, std::move(_slotBuffer), _slotDialMhz};
                haveFinished = true;
            }
            _discardCurrentSlot = false;
            _slotBuffer.clear();
            _currentSlotEpochSeconds = nowSlot;
            _slotDialMhz = _dialMhz.load();
        }
        // The audio of the very first, partial minute is kept too: its signals simply start later than the buffer does.
        const int64_t secondsIntoSlot = nowEpochMillis / 1000 - _currentSlotEpochSeconds;
        const size_t expectedSamples = static_cast<size_t>(secondsIntoSlot) * kDecodeSampleRateHz;
        if (_slotBuffer.empty() && expectedSamples > 0) _slotBuffer.assign(expectedSamples > 12000 * 3 ? std::min<size_t>(expectedSamples, 12000 * 60) : 0, 0.0f);   // keep the time axis: the minute starts at sample 0
        _slotBuffer.insert(_slotBuffer.end(), resampled.begin(), resampled.end());
    }
    if (haveFinished) {
        std::lock_guard lock(_queueMutex);
        _completedSlots.push_back(std::move(finished));
        _queueCv.notify_one();
    }
}

void JtRxController::SetDecodeCallback(std::function<void(std::vector<JtRxDecode>)> callback) {
    std::lock_guard lock(_callbackMutex);
    _onDecode = std::move(callback);
}

void JtRxController::SetFrequencyRange(double lowHz, double highHz) {
    _lowHz.store(lowHz);
    _highHz.store(highHz);
}

void JtRxController::SetDialFrequencyMhz(double mhz) {
    const double previous = _dialMhz.exchange(mhz);
    if (previous == mhz) return;
    std::lock_guard lock(_bufferMutex);
    if (_currentSlotEpochSeconds < 0 || _slotDialMhz == 0.0) {
        _slotDialMhz = mhz;
        return;
    }
    if (std::fabs(_slotDialMhz - mhz) <= 1e-6) return;
    if (_slotBuffer.size() < static_cast<size_t>(3 * kDecodeSampleRateHz)) {
        _slotDialMhz = mhz;   // the minute has only just begun: it can simply be on the new frequency
    } else if (_slotBuffer.size() + static_cast<size_t>(6 * kDecodeSampleRateHz) < static_cast<size_t>(60 * kDecodeSampleRateHz)) {
        _slotBuffer.clear();
        _slotDialMhz = mhz;
        _discardCurrentSlot = true;
    }
}

void JtRxController::RxLoop() {
    while (true) {
        CompletedSlot slot;
        {
            std::unique_lock lock(_queueMutex);
            _queueCv.wait(lock, [this] { return !_completedSlots.empty() || _stopping.load(); });
            if (_completedSlots.empty()) {
                if (_stopping.load()) return;
                continue;
            }
            slot = std::move(_completedSlots.front());
            _completedSlots.pop_front();
        }
        hl2::jt::JtDecodeOptions options;
        options.lowHz = _lowHz.load();
        options.highHz = _highHz.load();
        options.jt65ToneMultiplier = _toneMultiplier.load();
        const auto decoded = _mode == 65 ? hl2::jt::DecodeJt65Minute(slot.samples, options) : hl2::jt::DecodeJt9Minute(slot.samples, options);
        std::function<void(std::vector<JtRxDecode>)> callback;
        {
            std::lock_guard lock(_callbackMutex);
            callback = _onDecode;
        }
        if (!callback) continue;
        std::vector<JtRxDecode> out;
        for (const auto& d : decoded) out.push_back(JtRxDecode{slot.epochSeconds, d.mode, d.frequencyHz, d.dtSeconds, d.snrDb, d.message, slot.dialMhz});
        callback(std::move(out));
    }
}

} // namespace hl2::gui
