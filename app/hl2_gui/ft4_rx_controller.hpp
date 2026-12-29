#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "hl2/freedv/freedv_resampler.hpp"
#include "hl2/ft8/ft8_message.hpp"

// FT4 RX wiring (2026-10-02) - a sibling of Ft8RxController with the same
// shape (see its own header remarks for the full rationale), but FT4 uses
// 7.5-second T/R slots, not FT8's 15 - half of FT8's, matching the QEX
// paper's own "FT4... is twice as fast as FT8" description. 7.5s doesn't
// land on whole-second boundaries every cycle (alternates whole-second and
// half-second), so slot bookkeeping here is in MILLISECONDS throughout,
// unlike Ft8RxController's whole seconds.
namespace hl2::gui {

struct Ft4Decode {
    int64_t slotEpochMillis = 0; // the UTC 7.5-second slot this was decoded from
    hl2::ft8::StandardMessageFields fields;
    // See Ft8Decode::toneHz's own remarks (ft8_rx_controller.hpp) - same
    // thing, same reasoning, for FT4's winning sync candidate.
    double toneHz = 0.0;
    double snrDb = 0.0; // see hl2::ft8::ComputeFt4Snr's own remarks (ft4_rx.hpp)
};

class Ft4RxController {
public:
    explicit Ft4RxController(int inputSampleRateHz);
    ~Ft4RxController();
    Ft4RxController(const Ft4RxController&) = delete;
    Ft4RxController& operator=(const Ft4RxController&) = delete;

    void PushAudio(const float* samples, size_t count);
    void PushAudio(const float* samples, size_t count, int64_t nowEpochMillis);

    void SetDecodeCallback(std::function<void(std::vector<Ft4Decode>)> callback);

    // A slot is decoded twice: once shortly before it ends, so that most of its stations are known when the next slot begins, and
    // again when it is complete, which adds only the stations the first pass did not have. This is called after each pass, after
    // the decode callback, with that slot's start.
    void SetPassDoneCallback(std::function<void(int64_t)> callback);
    static constexpr int64_t kEarlyDecodeMillis = 6000;   // into the slot; a transmission that started on time has ended by 5.6 s
    void SetFrequencySearchRange(double minHz, double maxHz, double stepHz);
    void SetTimeSearchWindow(double windowSeconds, double stepSeconds);

    // For listening only, with nothing to reply to: no early pass, and a slot still waiting when the next one ends is dropped, so a
    // slow decode skips slots instead of falling further and further behind.
    void SetListenOnly() { _listenOnly.store(true); }

private:
    void RxLoop();
    void FinalizeSlot(int64_t finishedSlotEpochMillis, std::vector<float> samples);

    static constexpr int kDecodeSampleRateHz = 12000;
    hl2::freedv::Resampler _resampler;

    std::mutex _bufferMutex;
    std::vector<float> _slotBuffer;
    int64_t _currentSlotEpochMillis = -1;

    std::mutex _queueMutex;
    std::condition_variable _queueCv;
    std::deque<std::pair<int64_t, std::vector<float>>> _completedSlots;

    std::mutex _callbackMutex;
    std::function<void(std::vector<Ft4Decode>)> _onDecode;
    std::function<void(int64_t)> _onPassDone;
    int64_t _earlyQueuedSlot = -1;          // guarded by _bufferMutex
    int64_t _reportedSlot = -1;             // the two below belong to the decode thread
    std::set<std::string> _reportedMessages;

    // A narrower default search window than Ft8RxController's full
    // passband - not a cost limitation (the FFT-based search is just as
    // cheap for FT4 per the same reasoning as ft8_rx.cpp's own remarks),
    // just a starting point; SetFrequencySearchRange can widen it the
    // same way.
    std::atomic<double> _freqMinHz{200.0};
    std::atomic<double> _freqMaxHz{2900.0};
    std::atomic<double> _freqStepHz{3.125};
    std::atomic<double> _timeWindowSeconds{0.5};
    std::atomic<double> _timeStepSeconds{0.012};   // a quarter of an FT4 symbol

    std::thread _thread;
    std::atomic<bool> _stopping{false};
    std::atomic<bool> _listenOnly{false};
};

} // namespace hl2::gui
