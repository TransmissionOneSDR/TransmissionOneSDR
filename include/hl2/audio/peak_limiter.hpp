#pragma once

#include <span>

// RX output limiter, 2026-08-16 (user-reported: "RX volume... when dragged
// right it distorts and clips"). Confirmed via direct instrumentation
// (WasapiPlayer::PullResampledInto's own temporary debug print, same user
// report) that this is real, measured digital clipping - RX audio samples
// out of RxChannel::Process regularly exceed +-1.0 (observed peaks up to
// ~1.35, a genuine ~35% overshoot) on strong/fast signal transients, NOT a
// bug in the volume slider's own multiply (which was independently proven
// correct: volume=0 measured as exact 0.0 peak, every time). WDSP's own
// RXA chain (third_party/wdsp/Source/RXA.h, grepped in full) has NO output
// limiter of any kind - AGC alone, with its own real attack-time lag, can
// legitimately let a sudden strong transient through above its own target
// level before it has time to react; that overshoot is a normal AGC
// characteristic, not a misconfiguration (this app's own AGC Max Gain is
// already verified matching a known-good reference implementation's real
// live value). A limiter is the
// standard fix real SDR/audio software applies for exactly this case: a
// safety net against occasional AGC overshoot, not the primary level
// control (AGC/the AF volume slider still do that job).
namespace hl2::audio {

/// A simple real-time feedforward peak limiter with one-pole gain
/// smoothing - fast attack (catches a transient quickly, matching a
/// human ear's own fast attack-transient sensitivity), slower release
/// (avoids audible "pumping" as gain recovers). Deliberately NOT a hard
/// clamp: reduces gain smoothly as a sample approaches the ceiling
/// instead of flat-topping it, which sounds materially better for the
/// same peak-reduction amount.
class PeakLimiter {
public:
    /// sampleRate: the rate Process()'s samples arrive at (this app's own
    /// RxChannel output - AudioSampleRate, 48000). thresholdLinear: the
    /// ceiling this limiter holds peaks at or below, in linear amplitude
    /// (0.98 default - just under true full scale 1.0, leaving a hair of
    /// headroom so a limited peak still can't round-trip through any
    /// later float->int quantization and land exactly on a hard clip
    /// boundary). attackMs/releaseMs: standard real-time limiter time
    /// constants - 2ms attack is fast enough to catch a single-sample
    /// AGC-overshoot spike within its own audible rise time; 80ms release
    /// is slow enough that gain recovery after a brief loud peak isn't
    /// itself audible as pumping, matching typical broadcast/mastering
    /// limiter defaults for speech/voice content (this receiver's own
    /// primary use case).
    explicit PeakLimiter(double sampleRate, float thresholdLinear = 0.98f, double attackMs = 2.0, double releaseMs = 80.0);

    /// Limits `samples` in place. Stateful across calls (the gain envelope
    /// persists between buffers) - callers must use one PeakLimiter
    /// instance per continuous audio stream (this app uses one per
    /// receiver, RX1/RX2 each own their own instance, never shared).
    void Process(std::span<float> samples);

private:
    float _threshold;
    float _attackCoeff;
    float _releaseCoeff;
    float _gainState = 1.0f;
};

} // namespace hl2::audio
