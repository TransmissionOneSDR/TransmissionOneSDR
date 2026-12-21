#include "tone_finder.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace hl2::gui {

std::optional<FoundTone> FindStrongestTone(std::span<const float> audio, double sampleRate, double lowHz, double highHz, double neededDb) {
    if (sampleRate <= 0.0 || static_cast<double>(audio.size()) < sampleRate / 10.0) return std::nullopt;
    lowHz = std::max(lowHz, 20.0);
    highHz = std::min(highHz, sampleRate / 2.0 - 20.0);
    if (highHz - lowHz < 20.0) return std::nullopt;

    // A Hann window keeps a strong tone from spilling over the rest of the range.
    std::vector<double> windowed(audio.size());
    const double step = 2.0 * std::numbers::pi / static_cast<double>(audio.size() - 1);
    for (std::size_t i = 0; i < audio.size(); ++i) windowed[i] = static_cast<double>(audio[i]) * (0.5 - 0.5 * std::cos(step * static_cast<double>(i)));

    // Goertzel's method: the power at one frequency, one frequency per hertz of the range.
    const auto powerAt = [&](double hz) {
        const double coefficient = 2.0 * std::cos(2.0 * std::numbers::pi * hz / sampleRate);
        double a = 0.0, b = 0.0;
        for (const double sample : windowed) {
            const double next = sample + coefficient * a - b;
            b = a;
            a = next;
        }
        return a * a + b * b - coefficient * a * b;
    };

    std::vector<double> powers;
    for (double hz = lowHz; hz <= highHz; hz += 1.0) powers.push_back(powerAt(hz));
    const std::size_t best = static_cast<std::size_t>(std::max_element(powers.begin(), powers.end()) - powers.begin());
    std::vector<double> sorted = powers;
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2), sorted.end());
    const double typical = sorted[sorted.size() / 2];
    if (!(powers[best] > 1.0e-12)) return std::nullopt;   // silence
    // At the very edge of the range it is likely the skirt of something outside it.
    if (best == 0 || best + 1 == powers.size()) return std::nullopt;
    const double above = 10.0 * std::log10(powers[best] / std::max(typical, 1.0e-30));
    if (above < neededDb) return std::nullopt;

    // Between the one-hertz steps: a parabola through the peak and its neighbours, in dB.
    const double left = std::log(std::max(powers[best - 1], 1.0e-30));
    const double mid = std::log(powers[best]);
    const double right = std::log(std::max(powers[best + 1], 1.0e-30));
    const double bend = left - 2.0 * mid + right;
    const double shift = bend < 0.0 ? std::clamp(0.5 * (left - right) / bend, -0.5, 0.5) : 0.0;
    return FoundTone{lowHz + static_cast<double>(best) + shift, std::min(above, 120.0)};
}

double ZeroBeatDialHz(double dialHz, double toneHz, double pitchHz, bool upperSideband) {
    return dialHz + (upperSideband ? toneHz - pitchHz : pitchHz - toneHz);
}

} // namespace hl2::gui
