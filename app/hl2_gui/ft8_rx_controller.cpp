#include "ft8_rx_controller.hpp"

#include <chrono>

#include "hl2/ft8/ft8_multi.hpp"
#include "hl2/ft8/ft8_qso.hpp"

namespace hl2::gui {

namespace {
int64_t SlotStart(int64_t epochSeconds) { return (epochSeconds / 15) * 15; }

} // namespace

Ft8RxController::Ft8RxController(int inputSampleRateHz) : _resampler(inputSampleRateHz, kDecodeSampleRateHz) {
    _thread = std::thread([this] { RxLoop(); });
}

Ft8RxController::~Ft8RxController() {
    _stopping.store(true);
    _queueCv.notify_all();
    if (_thread.joinable()) _thread.join();
}

void Ft8RxController::PushAudio(const float* samples, size_t count) {
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
    PushAudio(samples, count, now);
}

void Ft8RxController::PushAudio(const float* samples, size_t count, int64_t nowEpochMillis) {
    const int64_t nowSlot = SlotStart(nowEpochMillis / 1000);

    std::vector<float> resampled;
    _resampler.Process(std::span<const float>(samples, count), resampled);

    std::vector<float> finishedBuffer;
    std::vector<float> earlyBuffer;
    int64_t finishedSlot = -1;
    {
        std::lock_guard lock(_bufferMutex);
        if (_currentSlotEpochSeconds < 0) {
            // First ever call: just start tracking the current slot, no
            // prior buffer to finalize (it would be a meaningless partial
            // slot with no defined start).
            _currentSlotEpochSeconds = nowSlot;
        } else if (nowSlot != _currentSlotEpochSeconds) {
            finishedBuffer = std::move(_slotBuffer);
            finishedSlot = _currentSlotEpochSeconds;
            _slotBuffer.clear();
            _currentSlotEpochSeconds = nowSlot;
        }
        _slotBuffer.insert(_slotBuffer.end(), resampled.begin(), resampled.end());
        // The early pass, once per slot. Not for a slot that was only joined part-way: its audio does not start at its start.
        if (!_listenOnly.load() && _earlyQueuedSlot != nowSlot && nowEpochMillis - nowSlot * 1000 >= kEarlyDecodeMillis &&
            _slotBuffer.size() >= static_cast<size_t>(kEarlyDecodeMillis * kDecodeSampleRateHz / 1000 * 3 / 4)) {
            _earlyQueuedSlot = nowSlot;
            earlyBuffer = _slotBuffer;
        }
    }

    if (finishedSlot >= 0) FinalizeSlot(finishedSlot, std::move(finishedBuffer));
    if (!earlyBuffer.empty()) FinalizeSlot(nowSlot, std::move(earlyBuffer));
}

void Ft8RxController::FinalizeSlot(int64_t finishedSlotEpochSeconds, std::vector<float> samples) {
    if (samples.empty()) return; // nothing accumulated (e.g. controller just started)
    std::lock_guard lock(_queueMutex);
    if (_listenOnly.load()) _completedSlots.clear();
    _completedSlots.emplace_back(finishedSlotEpochSeconds, std::move(samples));
    _queueCv.notify_one();
}

void Ft8RxController::SetDecodeCallback(std::function<void(std::vector<Ft8Decode>)> callback) {
    std::lock_guard lock(_callbackMutex);
    _onDecode = std::move(callback);
}

void Ft8RxController::SetPassDoneCallback(std::function<void(int64_t)> callback) {
    std::lock_guard lock(_callbackMutex);
    _onPassDone = std::move(callback);
}

void Ft8RxController::SetFrequencySearchRange(double minHz, double maxHz, double stepHz) {
    _freqMinHz.store(minHz);
    _freqMaxHz.store(maxHz);
    _freqStepHz.store(stepHz);
}

void Ft8RxController::SetTimeSearchWindow(double windowSeconds, double stepSeconds) {
    _timeWindowSeconds.store(windowSeconds);
    _timeStepSeconds.store(stepSeconds);
}

void Ft8RxController::RxLoop() {
    while (true) {
        std::pair<int64_t, std::vector<float>> slot;
        {
            std::unique_lock lock(_queueMutex);
            _queueCv.wait(lock, [this] { return !_completedSlots.empty() || _stopping.load(); });
            if (_stopping.load()) return;   // no one wants what is still waiting, and whoever is closing us is waiting
            if (_completedSlots.empty()) continue;
            slot = std::move(_completedSlots.front());
            _completedSlots.pop_front();
        }

        // Decoding (the sync search in particular - see ft8_rx.hpp's own
        // remarks on cost) happens here, off the audio callback and off
        // PushAudio's own caller, so a slow decode never risks audio
        // underruns - it just means this slot's result arrives a little
        // later, never blocking the next slot's accumulation (which is
        // already running on PushAudio's own caller independently).
        // Every station that can be decoded in this slot, strongest first. Transmissions nominally start 0.5 s into a slot, and
        // other people's clocks and audio delays move that both ways, so the search reaches further after the slot start than before.
        hl2::ft8::MultiDecodeOptions options;
        options.freqMinHz = _freqMinHz.load();
        options.freqMaxHz = _freqMaxHz.load();
        options.freqStepHz = _freqStepHz.load();
        options.startMinSeconds = -_timeWindowSeconds.load();
        options.startMaxSeconds = _timeWindowSeconds.load() + 1.0;
        options.timeStepSeconds = _timeStepSeconds.load();
        // The early pass is what auto reply waits for, so it stays one quick search; the end-of-slot one also subtracts.
        if (slot.second.size() < static_cast<size_t>((kEarlyDecodeMillis + 500) * kDecodeSampleRateHz / 1000)) options.passes = 1;
        if (slot.first != _reportedSlot) {
            _reportedSlot = slot.first;
            _reportedMessages.clear();
        }
        std::vector<Ft8Decode> decodes;
        for (const auto& d : hl2::ft8::DecodeFt8Signals(slot.second, static_cast<float>(kDecodeSampleRateHz), options))
            if (_reportedMessages.insert(hl2::ft8::FormatFt8Message(d.fields)).second)   // not already given by the early pass
                decodes.push_back(Ft8Decode{slot.first, d.fields, d.toneHz, d.snrDb});

        std::function<void(std::vector<Ft8Decode>)> callback;
        std::function<void(int64_t)> passDone;
        {
            std::lock_guard lock(_callbackMutex);
            callback = _onDecode;
            passDone = _onPassDone;
        }
        if (callback) callback(std::move(decodes));
        if (passDone) passDone(slot.first);
    }
}

} // namespace hl2::gui
