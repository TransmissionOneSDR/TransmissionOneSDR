#include "ft4_rx_controller.hpp"

#include <chrono>

#include "hl2/ft8/ft8_multi.hpp"
#include "hl2/ft8/ft8_qso.hpp"

namespace hl2::gui {

namespace {
constexpr int64_t kSlotMillis = 7500; // FT4's own T/R period - half of FT8's 15s
int64_t SlotStart(int64_t epochMillis) { return (epochMillis / kSlotMillis) * kSlotMillis; }

} // namespace

Ft4RxController::Ft4RxController(int inputSampleRateHz) : _resampler(inputSampleRateHz, kDecodeSampleRateHz) {
    _thread = std::thread([this] { RxLoop(); });
}

Ft4RxController::~Ft4RxController() {
    _stopping.store(true);
    _queueCv.notify_all();
    if (_thread.joinable()) _thread.join();
}

void Ft4RxController::PushAudio(const float* samples, size_t count) {
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
    PushAudio(samples, count, now);
}

void Ft4RxController::PushAudio(const float* samples, size_t count, int64_t nowEpochMillis) {
    const int64_t nowSlot = SlotStart(nowEpochMillis);

    std::vector<float> resampled;
    _resampler.Process(std::span<const float>(samples, count), resampled);

    std::vector<float> finishedBuffer;
    std::vector<float> earlyBuffer;
    int64_t finishedSlot = -1;
    {
        std::lock_guard lock(_bufferMutex);
        if (_currentSlotEpochMillis < 0) {
            _currentSlotEpochMillis = nowSlot;
        } else if (nowSlot != _currentSlotEpochMillis) {
            finishedBuffer = std::move(_slotBuffer);
            finishedSlot = _currentSlotEpochMillis;
            _slotBuffer.clear();
            _currentSlotEpochMillis = nowSlot;
        }
        _slotBuffer.insert(_slotBuffer.end(), resampled.begin(), resampled.end());
        // The early pass, once per slot. Not for a slot that was only joined part-way: its audio does not start at its start.
        if (!_listenOnly.load() && _earlyQueuedSlot != nowSlot && nowEpochMillis - nowSlot >= kEarlyDecodeMillis &&
            _slotBuffer.size() >= static_cast<size_t>(kEarlyDecodeMillis * kDecodeSampleRateHz / 1000 * 3 / 4)) {
            _earlyQueuedSlot = nowSlot;
            earlyBuffer = _slotBuffer;
        }
    }

    if (finishedSlot >= 0) FinalizeSlot(finishedSlot, std::move(finishedBuffer));
    if (!earlyBuffer.empty()) FinalizeSlot(nowSlot, std::move(earlyBuffer));
}

void Ft4RxController::FinalizeSlot(int64_t finishedSlotEpochMillis, std::vector<float> samples) {
    if (samples.empty()) return;
    std::lock_guard lock(_queueMutex);
    if (_listenOnly.load()) _completedSlots.clear();
    _completedSlots.emplace_back(finishedSlotEpochMillis, std::move(samples));
    _queueCv.notify_one();
}

void Ft4RxController::SetDecodeCallback(std::function<void(std::vector<Ft4Decode>)> callback) {
    std::lock_guard lock(_callbackMutex);
    _onDecode = std::move(callback);
}

void Ft4RxController::SetPassDoneCallback(std::function<void(int64_t)> callback) {
    std::lock_guard lock(_callbackMutex);
    _onPassDone = std::move(callback);
}

void Ft4RxController::SetFrequencySearchRange(double minHz, double maxHz, double stepHz) {
    _freqMinHz.store(minHz);
    _freqMaxHz.store(maxHz);
    _freqStepHz.store(stepHz);
}

void Ft4RxController::SetTimeSearchWindow(double windowSeconds, double stepSeconds) {
    _timeWindowSeconds.store(windowSeconds);
    _timeStepSeconds.store(stepSeconds);
}

void Ft4RxController::RxLoop() {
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
        std::vector<Ft4Decode> decodes;
        for (const auto& d : hl2::ft8::DecodeFt4Signals(slot.second, static_cast<float>(kDecodeSampleRateHz), options))
            if (_reportedMessages.insert(hl2::ft8::FormatFt8Message(d.fields)).second)   // not already given by the early pass
                decodes.push_back(Ft4Decode{slot.first, d.fields, d.toneHz, d.snrDb});

        std::function<void(std::vector<Ft4Decode>)> callback;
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
