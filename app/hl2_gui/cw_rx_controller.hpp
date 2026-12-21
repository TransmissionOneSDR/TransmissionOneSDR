#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "hl2/cw/cw_decoder.hpp"

// CW receive wiring (2026-10-19): same shape as JttyRxController - copies the receiver's 48 kHz audio off the real-time path and runs
// hl2::cw::CwDecoder on its own thread. Decoded characters are gathered into lines (a line ends after a few seconds of silence or when it
// gets long); the owner's callback fires on the worker thread and must hand over to the GUI thread itself.
namespace hl2::gui {

struct CwLine {
    std::string text;
    double toneHz = 0.0;
    double snrDb = 0.0;
    double wpm = 0.0;
};

class CwRxController {
public:
    using LineCallback = std::function<void(const CwLine&)>;
    explicit CwRxController(LineCallback onLine);
    ~CwRxController();
    CwRxController(const CwRxController&) = delete;
    CwRxController& operator=(const CwRxController&) = delete;

    /// 48 kHz mono receiver audio. Cheap; safe to call from the audio callback.
    void PushAudio(const float* samples, size_t count);

    /// Forget audio and timing (after a retune or when the decoder is switched on/off); a line in progress is sent first.
    void Reset();

    /// What the decoder sees right now, for the Settings > CW status line. Safe to call from any thread.
    struct Status {
        double secondsOfAudio = 0.0;   // audio received since the decoder was switched on
        bool signal = false;            // a steady tone is being followed
        double toneHz = 0.0;
        double snrDb = 0.0;
        double wpm = 0.0;
        int elements = 0;               // dots and dashes seen
    };
    [[nodiscard]] Status CurrentStatus() const;

private:
    void Loop();
    void Flush();

    LineCallback _onLine;
    hl2::cw::CwDecoder _decoder;
    std::mutex _mutex;
    std::condition_variable _cv;
    std::deque<std::vector<float>> _queue;
    size_t _queuedSamples = 0;
    bool _resetRequested = false;
    std::string _line;
    double _clockSeconds = 0.0;      // advances with the audio
    double _lastCharSeconds = 0.0;
    double _toneHz = 0.0, _snrDb = 0.0, _wpm = 0.0;
    std::atomic<double> _statusSeconds{0.0}, _statusTone{0.0}, _statusSnr{0.0}, _statusWpm{0.0};
    std::atomic<bool> _statusSignal{false};
    std::atomic<int> _statusElements{0};
    std::atomic<bool> _stopping{false};
    std::thread _thread;
};

} // namespace hl2::gui
