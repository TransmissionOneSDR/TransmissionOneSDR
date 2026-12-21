#include "hl2/audio/peak_limiter.hpp"

#include <cmath>

namespace hl2::audio {

namespace {
// Standard one-pole time-constant -> per-sample smoothing coefficient
// conversion (the same math every real-time compressor/limiter uses):
// coeff = exp(-1 / (sampleRate * timeSeconds)).
float TimeConstantToCoeff(double sampleRate, double timeMs) {
    return static_cast<float>(std::exp(-1.0 / (sampleRate * (timeMs / 1000.0))));
}
} // namespace

PeakLimiter::PeakLimiter(double sampleRate, float thresholdLinear, double attackMs, double releaseMs)
    : _threshold(thresholdLinear), _attackCoeff(TimeConstantToCoeff(sampleRate, attackMs)),
      _releaseCoeff(TimeConstantToCoeff(sampleRate, releaseMs)) {}

void PeakLimiter::Process(std::span<float> samples) {
    for (auto& s : samples) {
        float absSample = std::abs(s);
        // Target gain: 1.0 (no reduction) unless this sample alone would
        // exceed the threshold, in which case the gain that would pull it
        // exactly down to the threshold.
        float targetGain = (absSample > _threshold) ? (_threshold / absSample) : 1.0f;
        // Attack when gain needs to drop FASTER than the current envelope
        // (a new/bigger peak just arrived), release when recovering
        // toward 1.0 - the standard asymmetric limiter behavior.
        float coeff = (targetGain < _gainState) ? _attackCoeff : _releaseCoeff;
        _gainState = targetGain + coeff * (_gainState - targetGain);
        s *= _gainState;
        // Hard safety clamp, on top of the smoothed reduction above - a
        // one-pole envelope with no lookahead genuinely cannot guarantee
        // zero overshoot on a single ISOLATED spike (the gain hasn't had
        // time to ramp down yet on sample one - confirmed by this class's
        // own tests). This clamp is the backstop that makes "never
        // exceeds threshold" an actual guarantee rather than just a
        // smoothing effect - the smoothed gain above still does the real
        // work for anything sustained across more than a sample or two
        // (the common case), this only ever engages on that first-sample
        // edge case.
        if (s > _threshold) s = _threshold;
        else if (s < -_threshold) s = -_threshold;
    }
}

} // namespace hl2::audio
