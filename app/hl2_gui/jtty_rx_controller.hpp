#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "hl2/jtty/jtty_rx.hpp"

// JTTY receive wiring (2026-10-08): takes the receiver's 48 kHz audio from the real-time audio path (a cheap copy under a lock) and
// runs hl2::jtty::JttyReceiver - which does the heavy searching - on its own background thread. Qt-free like the FT8/FT4/WSPR
// controllers: the owner's message callback fires on the worker thread and must hand over to the GUI thread itself.
namespace hl2::gui {

class JttyRxController {
public:
    using MessageCallback = std::function<void(const hl2::jtty::MessageEvent&)>;
    explicit JttyRxController(MessageCallback onMessage);
    ~JttyRxController();
    JttyRxController(const JttyRxController&) = delete;
    JttyRxController& operator=(const JttyRxController&) = delete;

    /// 48 kHz mono receiver audio. Cheap; safe to call from the audio callback.
    void PushAudio(const float* samples, size_t count);

    /// Forget audio and half-received messages (after a retune or mode change).
    void Reset();

private:
    void Loop();

    hl2::jtty::JttyReceiver _receiver;
    std::mutex _mutex;
    std::condition_variable _cv;
    std::deque<std::vector<float>> _queue;
    size_t _queuedSamples = 0;
    bool _resetRequested = false;
    double _clockSeconds = 0.0; // advances with the audio, used only to label messages
    std::atomic<bool> _stopping{false};
    std::thread _thread;
};

} // namespace hl2::gui
