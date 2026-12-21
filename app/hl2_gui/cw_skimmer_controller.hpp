#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "hl2/cw/cw_skimmer.hpp"

// CW skimmer wiring (2026-11-02): same shape as CwRxController - copies the receiver's raw 192 kHz I/Q off the real-time path and runs
// hl2::cw::CwSkimmer on its own thread. Finished lines are handed to the callback on the worker thread together with the receiver's centre
// frequency at that moment; the owner hands over to the GUI thread itself.
namespace hl2::gui {

class CwSkimmerController {
public:
    using LineCallback = std::function<void(const hl2::cw::SkimLine&, double centerHz)>;
    explicit CwSkimmerController(LineCallback onLine);
    ~CwSkimmerController();
    CwSkimmerController(const CwSkimmerController&) = delete;
    CwSkimmerController& operator=(const CwSkimmerController&) = delete;

    /// Raw receiver I/Q at 192 kHz (separate arrays). Cheap; safe to call from the receive thread.
    void PushIq(const float* i, const float* q, size_t count);

    /// The receiver's centre frequency. A change (a retune) forgets the signals being followed: their frequencies no longer apply.
    void SetCenterHz(double hz);

    /// Forget everything (after a retune or when the skimmer is switched on).
    void Reset();

    [[nodiscard]] int ActiveChannels() const { return _active.load(std::memory_order_relaxed); }

private:
    void Loop();

    struct Chunk {
        std::vector<float> i, q;
    };

    LineCallback _onLine;
    hl2::cw::CwSkimmer _skimmer;
    std::mutex _mutex;
    std::condition_variable _cv;
    std::deque<Chunk> _queue;
    size_t _queuedSamples = 0;
    bool _resetRequested = false;
    std::atomic<double> _centerHz{0.0};
    std::atomic<int> _active{0};
    std::atomic<bool> _stopping{false};
    std::thread _thread;
};

} // namespace hl2::gui
