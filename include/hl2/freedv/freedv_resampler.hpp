#pragma once

#include <span>
#include <vector>

namespace hl2::freedv {

/// Mono float polyphase resampler, a thin RAII wrapper around WDSP's own
/// real `resampleF` (third_party/wdsp/Source/resample.c). Reused rather
/// than adding a second resampling engine to this project - it's already
/// linked into every build, its prototype filter is genuinely a proper
/// polyphase FIR (cutoff = 0.45 * min(inRate, outRate)), and its
/// interpolation gain is baked into the filter coefficients at
/// construction time (fir_bandpass is called with the interpolation
/// factor L as its own gain argument - verified by reading resample.c),
/// so callers never need to apply their own compensating gain.
class Resampler {
public:
    Resampler(int inRateHz, int outRateHz);
    ~Resampler();
    Resampler(const Resampler&) = delete;
    Resampler& operator=(const Resampler&) = delete;
    Resampler(Resampler&&) = delete;
    Resampler& operator=(Resampler&&) = delete;

    /// Resamples `in` and APPENDS the result to `out` (never clears it).
    /// Any block size is accepted; output count is whatever the polyphase
    /// state produces this call, not a fixed ratio of the input.
    void Process(std::span<const float> in, std::vector<float>& out);

    /// Zeroes the internal ring/phase - call on any stream discontinuity
    /// (PTT transition, FreeDV toggle) so stale samples can't bleed across.
    void Reset();

private:
    void* _state = nullptr;   // WDSP's own RESAMPLEF (resample.h stays a WDSP-internal header, not exposed here)
    int _l = 1, _m = 1;       // interpolation/decimation, cached for output sizing
    std::vector<float> _scratch;
};

} // namespace hl2::freedv
