#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "hl2/textmodes/psk31_decoder.hpp"
#include "hl2/textmodes/rtty_decoder.hpp"

// RTTY and PSK31 receive wiring (2026-11-02): same shape as CwRxController - copies the receiver's 48 kHz audio off the real-time path and
// runs one of hl2::textmodes::RttyDecoder / Psk31Decoder on its own thread. Decoded characters are gathered into lines (a line ends at a
// line feed, after a few seconds of silence, or when it gets long); the owner's callback fires on the worker thread and must hand over to
// the GUI thread itself.
namespace hl2::gui {

struct TextModeLine {
    std::string mode;     // "RTTY" or "PSK31"
    std::string text;
    double toneHz = 0.0;  // RTTY mark tone / PSK31 carrier, audio Hz
    double snrDb = 0.0;
};

struct TextModeConfig {
    enum class Mode { Off, Rtty, Psk31 };
    Mode mode = Mode::Off;
    double rttyMarkHz = 2125.0;
    double rttyShiftHz = 170.0;
    double rttyBaud = 45.45;
    bool rttyReverse = false;
    bool rttyAuto = true;
    double pskCarrierHz = 1000.0;
    bool pskAuto = true;
    double pskBaud = 31.25;       // Mode::Psk31 at this symbol rate (31.25, 62.5, 125, 250 or 500)
    bool pskQpsk = false;         // QPSK31 instead of BPSK
    std::string pskName = "PSK31"; // how the lines are labelled in Digital Decodes
};

class TextModeRxController {
public:
    using LineCallback = std::function<void(const TextModeLine&)>;
    explicit TextModeRxController(LineCallback onLine);
    ~TextModeRxController();
    TextModeRxController(const TextModeRxController&) = delete;
    TextModeRxController& operator=(const TextModeRxController&) = delete;

    /// 48 kHz mono receiver audio. Cheap; safe to call from the audio callback.
    void PushAudio(const float* samples, size_t count);

    /// Applies new settings (mode, tones, carrier). The decoder starts afresh when anything that matters changed.
    void Configure(const TextModeConfig& config);

    /// What the decoder sees right now, for the settings status line. Safe to call from any thread.
    struct Status {
        bool active = false;      // a signal is being decoded (RTTY: a tone pair present; PSK31: locked)
        double toneHz = 0.0;      // RTTY mark tone / PSK31 carrier currently in use
        double snrDb = 0.0;
    };
    [[nodiscard]] Status CurrentStatus() const;

private:
    void Loop();
    void Flush();

    LineCallback _onLine;
    hl2::textmodes::RttyDecoder _rtty;
    hl2::textmodes::Psk31Decoder _psk;
    TextModeConfig _config;       // worker thread's copy
    TextModeConfig _pending;      // set by Configure under the mutex
    bool _configChanged = false;
    std::mutex _mutex;
    std::condition_variable _cv;
    std::deque<std::vector<float>> _queue;
    size_t _queuedSamples = 0;
    std::string _line;
    double _clockSeconds = 0.0;
    double _lastCharSeconds = 0.0;
    double _lineTone = 0.0, _lineSnr = 0.0;
    std::atomic<bool> _enabled{false};   // mode != Off, readable from the audio thread
    std::atomic<bool> _statusActive{false};
    std::atomic<double> _statusTone{0.0}, _statusSnr{0.0};
    std::atomic<bool> _stopping{false};
    std::thread _thread;
};

} // namespace hl2::gui
