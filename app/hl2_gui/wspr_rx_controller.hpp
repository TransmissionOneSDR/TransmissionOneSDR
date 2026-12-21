#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "hl2/freedv/freedv_resampler.hpp"
#include "hl2/wspr/wspr_decoder.hpp"
#include "hl2/wspr/wspr_hash.hpp"
#include "hl2/wspr/wspr_message.hpp"

// WSPR RX wiring (2026-10-02): same "turn a continuous RX audio stream
// into per-slot decode attempts, decode on a background thread, marshal
// the result back to the GUI thread" shape as Ft8RxController/
// Ft4RxController (see ft8_rx_controller.hpp's own remarks) - but WSPR's
// slot is a 120-second (2-minute) UTC bucket, not FT8's 15s/FT4's 7.5s,
// and the transmission itself only occupies the first ~110.6s of each
// slot (starting 1s in - see hl2/wspr/wspr_rx.hpp's own
// `expectedStartSeconds` default), so one slot buffer holds some
// trailing silence/next-transmission lead-in that the decoder's own
// time search absorbs rather than this controller trimming it.
//
// Deliberately Qt-free, same testability reasoning as Ft8RxController.
namespace hl2::gui {

struct WsprDecode {
    int64_t slotEpochSeconds = 0; // the UTC 120-second slot this was decoded from
    hl2::wspr::WsprMessage message;
    // See Ft8Decode::toneHz's own remarks (ft8_rx_controller.hpp) - same
    // thing, same reasoning, for WSPR's own winning sync candidate
    // (hl2::wspr::WsprSyncCandidate::frequencyHz).
    double toneHz = 0.0;
    // SNR (dB, 2500 Hz reference bandwidth) and frequency drift (Hz) -
    // see hl2::wspr::ComputeWsprSnrAndDrift's own remarks (wspr_rx.hpp).
    // Needed for a real WSPRnet.org spot upload (its own "sig"/"drift"
    // fields - confirmed against WSJT-X's own wsprnet.cpp source).
    double snrDb = 0.0;
    double driftHz = 0.0;
    // Decode timing offset (seconds) - how much later/earlier than the
    // nominal "1 second after the even minute" start the real signal's
    // own sync search actually found it (WsprSyncCandidate::
    // startTimeSeconds minus the expectedStartSeconds passed to
    // DecodeWsprAudio). WSPRnet.org's own "dt" field - plain controller-
    // level arithmetic on data FindWsprSync already produces, not a new
    // DSP estimate like snrDb/driftHz.
    double dtSeconds = 0.0;
    // The radio's dial frequency (MHz) while this slot was being recorded, and whether it was a 15-minute (WSPR-15) slot and found by
    // the deep decoder. 0 = the dial frequency was never reported.
    double dialMhz = 0.0;
    bool wspr15 = false;
    bool deepDecode = false;
};

class WsprRxController {
public:
    // `inputSampleRateHz` is this app's RX audio rate (48000 Hz); resampled
    // internally to kDecodeSampleRateHz, chosen (12000 Hz) because it's the
    // rate hl2_wspr's own symbol period is an exact sample count at (8192
    // samples - see wspr_modulator.hpp's kWsprSymbolPeriodSeconds), same
    // reasoning as Ft8RxController's own kDecodeSampleRateHz choice.
    explicit WsprRxController(int inputSampleRateHz);
    ~WsprRxController();
    WsprRxController(const WsprRxController&) = delete;
    WsprRxController& operator=(const WsprRxController&) = delete;

    // Feeds one chunk of RX audio at the real current time. Cheap (a
    // resample and a buffer append under a lock) - decoding happens later,
    // off this call, on the controller's own thread. Implies source 0 -
    // see PushAudioFromSource's own remarks below for a caller that needs
    // to identify which of several receivers the audio came from.
    void PushAudio(const float* samples, size_t count);

    // Same, but with an explicit "now" (milliseconds since the Unix
    // epoch) - what the unit tests use to simulate crossing a 120-second
    // slot boundary without actually waiting 2 real minutes.
    void PushAudio(const float* samples, size_t count, int64_t nowEpochMillis);

    // Same as the two above, but with an explicit `source` identifying
    // which receiver this audio came from (e.g. RX1 vs RX2 - see
    // MainWindow's own "Use RX2" remarks, main_window.hpp). A distinct
    // name rather than an overload/default-argument on `source`, 2026-10-02
    // - an `int source` default parameter in the same position as
    // `int64_t nowEpochMillis` would make a 3-argument call ambiguous
    // (both are integer-literal-compatible), silently reinterpreting one
    // as the other. If a call arrives mid-slot with a different source
    // than whatever has been accumulating for the slot in progress, that
    // partial buffer is discarded (not appended to) before this call's
    // audio starts a fresh one - so switching sources mid-slot can never
    // splice two receivers' audio into one decode attempt; it just
    // produces one shorter, single-source buffer for that slot instead.
    void PushAudioFromSource(const float* samples, size_t count, int source);
    void PushAudioFromSource(const float* samples, size_t count, int source, int64_t nowEpochMillis);

    // Called once per completed 120-second slot with EVERY signal decoded in it (an empty list when there was none), on the
    // controller's OWN background thread. The caller must marshal to its own thread before touching any GUI state.
    // (2026-10-08: was one optional decode per slot; the whole-slot decoder finds them all.)
    void SetDecodeCallback(std::function<void(std::vector<WsprDecode>)> callback);

    // The frequency range (and step) searched within the resampled audio
    // passband, plus the start-time search window around each slot's
    // nominal t=1s (see hl2/wspr/wspr_rx.hpp's own expectedStartSeconds).
    // Defaults to hl2::wspr::DecodeWsprAudio's own defaults - widen at the
    // cost of proportionally more CPU time per slot (a several-second
    // decode is fine against a 120-second cycle, unlike FT8/FT4's much
    // tighter slots).
    void SetFrequencySearchRange(double minHz, double maxHz, double stepHz);
    void SetTimeSearchWindow(double windowSeconds, double stepSeconds);

    // A text file (one call per line) that remembers the calls seen in WSPR messages between runs, so a hashed call sign (type 3)
    // can be named even if its sender was last heard in an earlier session. Loaded now, saved after every slot that adds a call.
    void SetCallListFile(const std::string& path);

    // WSPR-2 (120 s slots, the usual mode) or WSPR-15 (900 s slots). Changing it throws away the slot being recorded.
    void SetWspr15(bool wspr15);
    [[nodiscard]] bool Wspr15() const { return _wspr15.load(); }

    // Deep decode (ordered-statistics, for very weak signals): -1 off, 0..5 how hard it tries. Only accepts stations already heard.
    void SetDeepDecodeDepth(int depth) { _deepDepth.store(depth); }

    // Tells the controller where the radio is tuned (MHz). Each slot is stamped with the frequency it began on, and a slot whose dial
    // frequency changes part-way through (a band hop or a manual retune) is dropped, so a decode is never filed under the wrong band.
    void SetDialFrequencyMhz(double mhz);

private:
    void PushAudioImpl(const float* samples, size_t count, int64_t nowEpochMillis, int source);
    void RxLoop();
    void FinalizeSlot(int64_t finishedSlotEpochSeconds, std::vector<float> samples, double dialMhz, bool wspr15);

    static constexpr int kDecodeSampleRateHz = 12000;
    hl2::freedv::Resampler _resampler;

    std::mutex _bufferMutex;
    std::vector<float> _slotBuffer;
    int64_t _currentSlotEpochSeconds = -1;
    int _currentSlotSource = 0; // which source _slotBuffer is accumulating for the in-progress slot - see PushAudioFromSource's own remarks
    double _slotDialMhz = 0.0;   // the dial frequency the slot in progress began on (0 = not reported)
    bool _slotWspr15 = false;
    bool _discardCurrentSlot = false;   // the dial moved during this slot - see SetDialFrequencyMhz
    std::atomic<double> _dialMhz{0.0};
    std::atomic<bool> _wspr15{false};
    std::atomic<int> _deepDepth{-1};

    std::mutex _queueMutex;
    std::condition_variable _queueCv;
    struct CompletedSlot {
        int64_t epochSeconds = 0;
        std::vector<float> samples;
        double dialMhz = 0.0;
        bool wspr15 = false;
    };
    std::deque<CompletedSlot> _completedSlots;

    std::mutex _callbackMutex;
    std::function<void(std::vector<WsprDecode>)> _onDecode;
    hl2::wspr::WsprHashTable _hashes; // calls seen so far, to name hashed (type 3) senders; touched only by the decode thread
    std::mutex _hashMutex;
    std::string _callListPath;

    std::atomic<double> _freqMinHz{1400.0};
    std::atomic<double> _freqMaxHz{1600.0};
    std::atomic<double> _freqStepHz{0.5};
    std::atomic<double> _timeWindowSeconds{1.0};
    std::atomic<double> _timeStepSeconds{0.1};

    std::thread _thread;
    std::atomic<bool> _stopping{false};
};

} // namespace hl2::gui
