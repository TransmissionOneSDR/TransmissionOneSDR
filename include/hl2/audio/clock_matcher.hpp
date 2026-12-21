#pragma once

// Clock matching for an audio output (2026-11-29). The radio's audio and a sound card (or virtual cable) each keep their
// own time, a few hundred parts per million apart at most. Left alone, the waiting audio slowly grows (the delay creeps up,
// then a lump is thrown away) or runs out (a gap, again and again). This watches how much is waiting and plays very
// slightly faster or slower to hold it near a target - by no more than 0.05%, which moves a 1500 Hz tone by under 1 Hz.
// Pure rules, no audio device: the player asks before each pull. (WDSP's rmatch.c does this job for fixed block sizes;
// the player here pulls whatever the device has room for.)

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace hl2::audio {

class ClockMatcher {
public:
    static constexpr double kMostChange = 0.0005;       // 500 parts per million
    static constexpr double kPull = 0.001;              // change per whole target's worth of error
    static constexpr double kAveragingSeconds = 5.0;    // so that the lumpiness of audio blocks is not followed
    static constexpr double kResyncAt = 4.0;            // times the target: something stalled; drop back at once

    struct Plan {
        double step = 1.0;          // source frames to use for each frame played
        std::size_t drop = 0;       // frames to throw away first
        bool hold = false;          // play silence: still building the cushion up
    };

    ClockMatcher(double rate, double targetSeconds)
        : _rate(rate > 0.0 ? rate : 48000.0), _target(std::max(1.0, _rate * targetSeconds)) {}

    [[nodiscard]] double TargetFrames() const { return _target; }

    /// `waiting` frames are in the buffer and the device wants `wanted` of them now.
    [[nodiscard]] Plan Next(std::size_t waiting, std::size_t wanted) {
        Plan plan;
        if (_priming) {
            if (static_cast<double>(waiting) < _target) {
                plan.hold = true;
                return plan;
            }
            _priming = false;
            _average = _target;
        }
        if (waiting < wanted + 2) {   // run out (the source stopped, or a long stall): build the cushion up again
            _priming = true;
            return plan;              // what is left is played out
        }
        if (static_cast<double>(waiting) > kResyncAt * _target) {
            plan.drop = waiting - static_cast<std::size_t>(_target);
            waiting -= plan.drop;
            _average = _target;
        }
        const double share = std::min(1.0, static_cast<double>(wanted) / _rate / kAveragingSeconds);
        _average += (static_cast<double>(waiting) - _average) * share;
        plan.step = 1.0 + std::clamp(kPull * (_average - _target) / _target, -kMostChange, kMostChange);
        return plan;
    }

private:
    double _rate;
    double _target;
    double _average = 0.0;
    bool _priming = true;
};

} // namespace hl2::audio
