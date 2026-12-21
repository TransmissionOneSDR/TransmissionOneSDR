#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "hl2/freedv/freedv_resampler.hpp"
#include "hl2/jt/jt_modem.hpp"

// JT9 / JT65 receive wiring (2026-11-01): the same shape as WsprRxController - a continuous RX audio stream is cut into 60-second UTC-minute slots, each slot is
// decoded on the controller's own thread, and the result goes to a callback the caller marshals to the GUI thread. One controller per mode (they have their own
// decoders and may run together). Qt-free, so it can be tested without a GUI.
namespace hl2::gui {

struct JtRxDecode {
    int64_t slotEpochSeconds = 0;   // the UTC minute this was decoded from
    int mode = 9;                   // 9 = JT9, 65 = JT65
    double toneHz = 0.0;            // the sync tone's audio frequency
    double dtSeconds = 0.0;
    int snrDb = -30;
    std::string message;
    double dialMhz = 0.0;           // the radio's dial frequency while the slot was recorded (0 = not reported)
};

class JtRxController {
public:
    /// `mode` is 9 or 65; `inputSampleRateHz` is the RX audio rate (48000), resampled to 12 kHz.
    JtRxController(int inputSampleRateHz, int mode);
    ~JtRxController();
    JtRxController(const JtRxController&) = delete;
    JtRxController& operator=(const JtRxController&) = delete;

    /// One chunk of RX audio at the real time (cheap: a resample and an append). Decoding happens later on the controller's own thread.
    void PushAudio(const float* samples, size_t count);
    /// The same with an explicit "now" (ms since the Unix epoch), for tests.
    void PushAudio(const float* samples, size_t count, int64_t nowEpochMillis);

    /// Called once per finished minute with every signal decoded in it (empty when none), on the controller's own thread.
    void SetDecodeCallback(std::function<void(std::vector<JtRxDecode>)> callback);
    /// The radio's dial frequency; a change in the middle of a minute throws that minute away (it would mix two bands).
    void SetDialFrequencyMhz(double mhz);
    void SetFrequencyRange(double lowHz, double highHz);
    /// JT65 only: 1 = JT65A, 2 = JT65B, 4 = JT65C (how many times farther apart the tones are).
    void SetJt65ToneMultiplier(int multiplier) { _toneMultiplier.store(multiplier == 2 || multiplier == 4 ? multiplier : 1); }

private:
    void RxLoop();

    static constexpr int kDecodeSampleRateHz = 12000;
    const int _mode;
    hl2::freedv::Resampler _resampler;

    std::mutex _bufferMutex;
    std::vector<float> _slotBuffer;
    int64_t _currentSlotEpochSeconds = -1;
    double _slotDialMhz = 0.0;
    bool _discardCurrentSlot = false;
    std::atomic<double> _dialMhz{0.0};

    std::mutex _queueMutex;
    std::condition_variable _queueCv;
    struct CompletedSlot {
        int64_t epochSeconds = 0;
        std::vector<float> samples;
        double dialMhz = 0.0;
    };
    std::deque<CompletedSlot> _completedSlots;

    std::mutex _callbackMutex;
    std::function<void(std::vector<JtRxDecode>)> _onDecode;
    std::atomic<double> _lowHz{200.0};
    std::atomic<double> _highHz{3000.0};
    std::atomic<int> _toneMultiplier{1};

    std::thread _thread;
    std::atomic<bool> _stopping{false};
};

} // namespace hl2::gui
