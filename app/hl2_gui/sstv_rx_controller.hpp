#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "hl2/textmodes/sstv_decoder.hpp"

// SSTV receive wiring (2026-11-03): same shape as TextModeRxController - copies the receiver's 48 kHz audio off the real-time path and
// runs hl2::textmodes::SstvDecoder on its own thread. The owner polls Get() (a copy of the picture so far) from the GUI thread.
namespace hl2::gui {

class SstvRxController {
public:
    SstvRxController();
    ~SstvRxController();
    SstvRxController(const SstvRxController&) = delete;
    SstvRxController& operator=(const SstvRxController&) = delete;

    /// Off: audio is ignored and a picture in progress is dropped.
    void SetEnabled(bool enabled);
    [[nodiscard]] bool Enabled() const { return _enabled.load(std::memory_order_relaxed); }

    /// 48 kHz mono receiver audio. Cheap; safe to call from the audio callback.
    void PushAudio(const float* samples, size_t count);

    struct Snapshot {
        bool receiving = false;
        bool haveImage = false;
        hl2::textmodes::SstvMode mode = hl2::textmodes::SstvMode::MartinM1;
        int linesDone = 0;
        int width = 0;
        int height = 0;
        int picturesStarted = 0;
        int picturesFinished = 0;                 // goes up by one when a picture ends (complete, or the signal stopped part way)
        std::vector<std::uint8_t> rgb;            // width x height x 3
    };
    [[nodiscard]] Snapshot Get() const;

    /// "Is it hearing anything": light to read, updated after every chunk of audio (no picture copy), so the HUD can show it while it waits.
    struct Diagnostics {
        float levelDb = -120.0f;      // loudness of the audio the decoder is being given, dB below full scale (RMS of the last chunk)
        float toneHz = 0.0f;          // the tone the decoder hears now
        int leaderMs = 0;             // of the last 300 ms, how many were near the 1900 Hz header tone
        int rejectedHeaders = 0;      // headers heard but refused
        int lastRejectedCode = -1;    // -2 parity, otherwise the mode code it did not know
        long long chunks = 0;         // chunks of audio received since SSTV was switched on (0 = nothing is arriving)
    };
    [[nodiscard]] Diagnostics GetDiagnostics() const;

private:
    void Loop();
    void Publish(bool force);

    hl2::textmodes::SstvDecoder _decoder{48000.0};   // worker thread only
    std::mutex _mutex;                               // guards the queue and _reset
    std::condition_variable _cv;
    std::deque<std::vector<float>> _queue;
    size_t _queuedSamples = 0;
    bool _reset = false;
    std::atomic<bool> _enabled{false};
    std::atomic<bool> _stopping{false};

    mutable std::mutex _diagMutex;
    Diagnostics _diag;
    mutable std::mutex _shareMutex;                  // guards _shared
    Snapshot _shared;
    long long _publishedLines = -1;           // a key made of lines done, pictures started and the receiving flag
    int _finishedCount = 0;
    std::thread _thread;
};

// How the SSTV picture HUD item (kind 20) reaches the receiver without the HUD code knowing the main window: the main window fills these in once
// when it is built and empties them when it goes (see MainWindow). Both are called on the GUI thread.
struct SstvHudBridge {
    std::function<SstvRxController::Snapshot()> snapshot;
    std::function<bool()> enabled;   // SSTV receive is switched on
    std::function<SstvRxController::Diagnostics()> diagnostics;   // optional: what the decoder hears while it waits
    static SstvHudBridge& Instance() {
        static SstvHudBridge bridge;
        return bridge;
    }
};

} // namespace hl2::gui
