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

// FT8 RX wiring (2026-10-02): turns a continuous stream of RX audio into
// per-slot decode attempts. Mirrors this app's existing FreeDV RX thread's
// queue/mutex/condition-variable shape (MainWindow::FreeDvRxLoop in
// main_window.cpp), but FT8 has no continuous codec state to carry between
// calls - each 15-second UTC slot is decoded independently, so there's no
// equivalent of FreeDV's Reset()-on-PTT-transition concern.
//
// Deliberately Qt-free (no QObject/signals) so it's unit-testable without
// a QApplication, same "pure logic split out for testability" convention
// as band_conditions.hpp/operator_profile.hpp elsewhere in this directory
// - MainWindow owns one, taps RX audio into it, and marshals
// SetDecodeCallback's callback (which fires on the decode thread) to the
// GUI thread itself.
namespace hl2::gui {

struct Ft8Decode {
    int64_t slotEpochSeconds = 0; // the UTC 15-second slot this was decoded from
    hl2::ft8::StandardMessageFields fields;
    // The winning sync candidate's audio tone frequency (Hz, offset above
    // the VFO - hl2::ft8::SyncCandidate::baseFrequencyHz), 2026-10-02 -
    // added for the spectrum-display decode-marker feature (MainWindow's
    // own OnFt8Decoded). RxLoop inlines ft8_rx.cpp's own DecodeFt8Audio
    // pipeline (FindFt8Sync -> ComputeFt8Llrs -> DecodeLdpc174 ->
    // VerifyAndStripCrc14 -> UnpackStandardMessage, all already-public
    // functions) instead of calling that convenience wrapper, purely so
    // this field can be captured - no decode LOGIC is duplicated, this
    // just re-sequences the same public calls DecodeFt8Audio itself
    // makes, so hl2_ft8's own tests/API are untouched.
    double toneHz = 0.0;
    // SNR (dB, 2500 Hz reference bandwidth) - see hl2::ft8::ComputeFt8Snr's
    // own remarks (ft8_rx.hpp). Needed for a real PSK Reporter upload.
    double snrDb = 0.0;
};

class Ft8RxController {
public:
    // `inputSampleRateHz` is the sample rate of audio passed to PushAudio
    // (this app's RX audio is 48000 Hz; see main_window.cpp's own "AF
    // SampleRate (48000)" convention) - resampled internally to
    // kDecodeSampleRateHz for the FT8 decoder.
    explicit Ft8RxController(int inputSampleRateHz);
    ~Ft8RxController();
    Ft8RxController(const Ft8RxController&) = delete;
    Ft8RxController& operator=(const Ft8RxController&) = delete;

    // Feeds one chunk of RX audio at the real current time. Cheap (a
    // resample and a buffer append under a lock) - decoding happens later,
    // off this call, on the controller's own thread.
    void PushAudio(const float* samples, size_t count);

    // Same, but with an explicit "now" (milliseconds since the Unix
    // epoch) instead of reading the real clock - what the unit tests use
    // to simulate a real-time stream crossing slot boundaries without
    // actually waiting 15 real seconds.
    void PushAudio(const float* samples, size_t count, int64_t nowEpochMillis);

    // Called once per completed slot - with a value on a successful
    // decode, std::nullopt otherwise - on the controller's OWN background
    // thread. The caller must marshal to its own thread before touching
    // any GUI state.
    void SetDecodeCallback(std::function<void(std::vector<Ft8Decode>)> callback);

    // A slot is decoded twice: once shortly before it ends, so that most of its stations are known when the next slot begins, and
    // again when it is complete, which adds only the stations the first pass did not have. This is called after each pass, after
    // the decode callback, with that slot's start.
    void SetPassDoneCallback(std::function<void(int64_t)> callback);
    static constexpr int64_t kEarlyDecodeMillis = 13500;   // into the slot; a transmission that started on time has ended by 13.2 s

    // The frequency range (and step) searched within the resampled audio
    // passband, plus the time-offset search window around each slot's
    // nominal t=0. Defaults to a deliberately modest span (see
    // ft8_rx_controller.cpp's own remarks on why) - widen at the cost of
    // proportionally more CPU time per slot.
    void SetFrequencySearchRange(double minHz, double maxHz, double stepHz);
    void SetTimeSearchWindow(double windowSeconds, double stepSeconds);

    // For listening only, with nothing to reply to: no early pass, and a slot still waiting when the next one ends is dropped, so a
    // slow decode skips slots instead of falling further and further behind.
    void SetListenOnly() { _listenOnly.store(true); }

private:
    void RxLoop();
    void FinalizeSlot(int64_t finishedSlotEpochSeconds, std::vector<float> samples);

    static constexpr int kDecodeSampleRateHz = 12000;
    hl2::freedv::Resampler _resampler;

    std::mutex _bufferMutex;
    std::vector<float> _slotBuffer;
    int64_t _currentSlotEpochSeconds = -1;

    std::mutex _queueMutex;
    std::condition_variable _queueCv;
    std::deque<std::pair<int64_t, std::vector<float>>> _completedSlots;

    std::mutex _callbackMutex;
    std::function<void(std::vector<Ft8Decode>)> _onDecode;
    std::function<void(int64_t)> _onPassDone;
    int64_t _earlyQueuedSlot = -1;          // guarded by _bufferMutex
    int64_t _reportedSlot = -1;             // the two below belong to the decode thread
    std::set<std::string> _reportedMessages;

    // A realistic full FT8 sub-band width by default - affordable now that
    // ft8_rx.cpp's sync search is FFT-based (searching a wide band no
    // longer costs meaningfully more than a narrow one; see its own
    // remarks). The old narrow 1500-1800 Hz default predates that rewrite.
    std::atomic<double> _freqMinHz{200.0};
    std::atomic<double> _freqMaxHz{2900.0};
    std::atomic<double> _freqStepHz{3.125};
    std::atomic<double> _timeWindowSeconds{1.0};
    std::atomic<double> _timeStepSeconds{0.02};

    std::thread _thread;
    std::atomic<bool> _stopping{false};
    std::atomic<bool> _listenOnly{false};
};

} // namespace hl2::gui
