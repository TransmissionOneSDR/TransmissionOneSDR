#pragma once

// Shared biquad filter building block for the voice-finishing chain (2026-08-29,
// see tx_finishing_chain.hpp's own remarks for the full feature background).
// One small, reusable Direct-Form-II-transposed biquad + a handful of free
// functions computing standard, textbook filter coefficients (RBJ Audio EQ
// Cookbook / classic Butterworth crossover formulas - public-domain math,
// not ported from any specific project's source). Used by the TX EQ and
// TxDeEsser (sibilance bandpass). Crossover filters can be built from
// two cascaded
// Butterworth-2 stages each).
namespace hl2::audio {

struct BiquadCoeffs {
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
    float a1 = 0.0f, a2 = 0.0f; // a0 already normalized to 1 by every Make* function below
};

/// One second-order IIR section, Direct Form II Transposed (the standard
/// numerically-well-behaved form for float coefficients). Stateful across
/// calls - one instance per continuous signal path, same convention
/// PeakLimiter already established for this codebase's other native DSP
/// stages.
class Biquad {
public:
    void SetCoeffs(const BiquadCoeffs& c) { _c = c; }

    [[nodiscard]] float ProcessSample(float x) {
        float y = _c.b0 * x + _z1;
        _z1 = _c.b1 * x - _c.a1 * y + _z2;
        _z2 = _c.b2 * x - _c.a2 * y;
        return y;
    }

    void Reset() { _z1 = _z2 = 0.0f; }

private:
    BiquadCoeffs _c;
    float _z1 = 0.0f, _z2 = 0.0f;
};

/// RBJ Audio EQ Cookbook peaking-EQ formula - a symmetric bell boost/cut
/// centered at freqHz, gainDb positive or negative, Q controlling bandwidth.
[[nodiscard]] BiquadCoeffs MakePeakingEq(double sampleRate, double freqHz, double gainDb, double q);

/// RBJ Cookbook constant-skirt-gain bandpass (peak gain = Q, the usual
/// choice for a detector/sidechain filter rather than an audible EQ band).
[[nodiscard]] BiquadCoeffs MakeBandpass(double sampleRate, double freqHz, double q);

/// Standard 2nd-order Butterworth lowpass/highpass (RBJ Cookbook, Q = 1/sqrt(2)
/// baked in) - cascading one of these TWICE at the same frequency produces a
/// 4th-order Linkwitz-Riley section, which is what makes a multiband
/// crossover sum back to a flat response when its bands are recombined
/// (the standard reason LR crossovers, not plain Butterworth, are used for
/// this).
[[nodiscard]] BiquadCoeffs MakeLowpassButterworth2(double sampleRate, double freqHz);
[[nodiscard]] BiquadCoeffs MakeHighpassButterworth2(double sampleRate, double freqHz);

} // namespace hl2::audio
