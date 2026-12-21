#include "hl2/audio/biquad.hpp"

#include <cmath>

namespace hl2::audio {

namespace {
// MSVC doesn't define kPi without _USE_MATH_DEFINES (which must be set
// before any standard header is first included, fragile to rely on here) -
// a local constant sidesteps that entirely.
constexpr double kPi = 3.14159265358979323846;
} // namespace

BiquadCoeffs MakePeakingEq(double sampleRate, double freqHz, double gainDb, double q) {
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * freqHz / sampleRate;
    const double cosW0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * q);

    const double a0 = 1.0 + alpha / a;
    BiquadCoeffs c;
    c.b0 = static_cast<float>((1.0 + alpha * a) / a0);
    c.b1 = static_cast<float>((-2.0 * cosW0) / a0);
    c.b2 = static_cast<float>((1.0 - alpha * a) / a0);
    c.a1 = static_cast<float>((-2.0 * cosW0) / a0);
    c.a2 = static_cast<float>((1.0 - alpha / a) / a0);
    return c;
}

BiquadCoeffs MakeBandpass(double sampleRate, double freqHz, double q) {
    const double w0 = 2.0 * kPi * freqHz / sampleRate;
    const double cosW0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * q);

    const double a0 = 1.0 + alpha;
    BiquadCoeffs c;
    c.b0 = static_cast<float>(alpha / a0); // constant skirt gain, peak gain = Q
    c.b1 = 0.0f;
    c.b2 = static_cast<float>(-alpha / a0);
    c.a1 = static_cast<float>((-2.0 * cosW0) / a0);
    c.a2 = static_cast<float>((1.0 - alpha) / a0);
    return c;
}

BiquadCoeffs MakeLowpassButterworth2(double sampleRate, double freqHz) {
    constexpr double kQ = 0.70710678118654752; // 1/sqrt(2) - Butterworth (maximally flat) response
    const double w0 = 2.0 * kPi * freqHz / sampleRate;
    const double cosW0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * kQ);

    const double a0 = 1.0 + alpha;
    BiquadCoeffs c;
    c.b1 = static_cast<float>((1.0 - cosW0) / a0);
    c.b0 = c.b1 / 2.0f;
    c.b2 = c.b0;
    c.a1 = static_cast<float>((-2.0 * cosW0) / a0);
    c.a2 = static_cast<float>((1.0 - alpha) / a0);
    return c;
}

BiquadCoeffs MakeHighpassButterworth2(double sampleRate, double freqHz) {
    constexpr double kQ = 0.70710678118654752;
    const double w0 = 2.0 * kPi * freqHz / sampleRate;
    const double cosW0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * kQ);

    const double a0 = 1.0 + alpha;
    BiquadCoeffs c;
    c.b1 = static_cast<float>(-(1.0 + cosW0) / a0);
    c.b0 = static_cast<float>((1.0 + cosW0) / (2.0 * a0));
    c.b2 = c.b0;
    c.a1 = static_cast<float>((-2.0 * cosW0) / a0);
    c.a2 = static_cast<float>((1.0 - alpha) / a0);
    return c;
}

} // namespace hl2::audio
