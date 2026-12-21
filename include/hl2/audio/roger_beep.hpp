#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace hl2::audio {

/// The "roger beep" sent at the end of a voice transmission, so the other station knows the operator has finished and it is their turn.
enum class RogerBeepStyle : int {
    Classic = 0,      ///< one short tone at the chosen pitch
    Quindar = 1,      ///< the 2525 Hz, quarter-second "Quindar" tone (ignores the pitch)
    RisingTwoTone = 2,///< two notes, the second a fifth higher
    FallingTwoTone = 3,
    ChirpUp = 4,      ///< a quick upward sweep
    MorseK = 5,       ///< "K" (-.-) = "go ahead", sent as tone
    Blip = 6,         ///< a very short, discreet blip
};

inline constexpr int kRogerBeepStyleCount = 7;

namespace detail {
/// Appends a tone of `ms` milliseconds sweeping from `startHz` to `endHz`, with raised-cosine ramps at both ends so it never clicks.
inline void AppendTone(std::vector<float>& out, double startHz, double endHz, double ms, double level, int rate, double phase0 = 0.0) {
    const int n = std::max(1, static_cast<int>(std::lround(ms * rate / 1000.0)));
    const int ramp = std::max(1, std::min(n / 2, static_cast<int>(std::lround(0.008 * rate)))); // 8 ms
    double phase = phase0;
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / n;
        const double hz = startHz + (endHz - startHz) * t;
        phase += 2.0 * 3.14159265358979323846 * hz / rate;
        double env = 1.0;
        if (i < ramp) env = 0.5 - 0.5 * std::cos(3.14159265358979323846 * i / ramp);
        else if (i >= n - ramp) env = 0.5 - 0.5 * std::cos(3.14159265358979323846 * (n - 1 - i) / ramp);
        out.push_back(static_cast<float>(level * env * std::sin(phase)));
    }
}
inline void AppendSilence(std::vector<float>& out, double ms, int rate) {
    out.insert(out.end(), static_cast<size_t>(std::max(0L, std::lround(ms * rate / 1000.0))), 0.0f);
}
} // namespace detail

/// Builds the beep: a short pause (so it does not run into the last word), then the tone(s). `pitchHz` is clamped to 300-3000 Hz and
/// `level` (0..1) is the peak amplitude. Mono samples at `sampleRate`.
inline std::vector<float> SynthesizeRogerBeep(RogerBeepStyle style, double pitchHz, double level, int sampleRate) {
    pitchHz = std::clamp(pitchHz, 300.0, 3000.0);
    level = std::clamp(level, 0.0, 1.0);
    std::vector<float> out;
    detail::AppendSilence(out, 40.0, sampleRate);
    using detail::AppendTone;
    switch (style) {
        case RogerBeepStyle::Quindar: AppendTone(out, 2525.0, 2525.0, 250.0, level, sampleRate); break;
        case RogerBeepStyle::RisingTwoTone:
            AppendTone(out, pitchHz, pitchHz, 90.0, level, sampleRate);
            detail::AppendSilence(out, 20.0, sampleRate);
            AppendTone(out, pitchHz * 1.5, pitchHz * 1.5, 110.0, level, sampleRate);
            break;
        case RogerBeepStyle::FallingTwoTone:
            AppendTone(out, pitchHz * 1.5, pitchHz * 1.5, 90.0, level, sampleRate);
            detail::AppendSilence(out, 20.0, sampleRate);
            AppendTone(out, pitchHz, pitchHz, 110.0, level, sampleRate);
            break;
        case RogerBeepStyle::ChirpUp: AppendTone(out, pitchHz * 0.7, pitchHz * 1.6, 180.0, level, sampleRate); break;
        case RogerBeepStyle::MorseK: {
            constexpr double dit = 50.0;
            AppendTone(out, pitchHz, pitchHz, 3 * dit, level, sampleRate);
            detail::AppendSilence(out, dit, sampleRate);
            AppendTone(out, pitchHz, pitchHz, dit, level, sampleRate);
            detail::AppendSilence(out, dit, sampleRate);
            AppendTone(out, pitchHz, pitchHz, 3 * dit, level, sampleRate);
            break;
        }
        case RogerBeepStyle::Blip: AppendTone(out, pitchHz, pitchHz, 70.0, level, sampleRate); break;
        case RogerBeepStyle::Classic:
        default: AppendTone(out, pitchHz, pitchHz, 150.0, level, sampleRate); break;
    }
    return out;
}

} // namespace hl2::audio
