#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numbers>
#include <span>
#include <vector>

#include "hl2/rx888/ddc.hpp"   // DesignLowPass

// HF weather fax: the picture is a tone in the receiver's audio, 1500 Hz for black up to 2300 Hz for white, 120 lines a minute,
// 1810 points to a line (index of co-operation 576, the usual one).
namespace hl2::hf {

class WeatherFax {
public:
    static constexpr int kWidth = 1810;

    explicit WeatherFax(double sampleRate = 48000.0)
        : _rate(sampleRate), _taps(hl2::rx888::DesignLowPass(sampleRate, 900.0, 1900.0, 40.0)), _history(_taps.size() * 2) {}

    /// Corrects a slanted picture: the sound card's and station's clocks never agree exactly.
    void SetSlantPpm(double ppm) { _ppm = ppm; }

    /// Appends each line the audio completes (kWidth grey points apiece).
    void Process(std::span<const float> audio, std::vector<std::vector<std::uint8_t>>& lines) {
        const std::size_t n = _taps.size();
        const double perPoint = _rate * 0.5 * (1.0 + _ppm * 1e-6) / kWidth;
        for (const float sample : audio) {
            _angle = std::fmod(_angle + 2.0 * std::numbers::pi * 1900.0 / _rate, 2.0 * std::numbers::pi);
            const std::complex<float> mixed(sample * static_cast<float>(std::cos(_angle)), -sample * static_cast<float>(std::sin(_angle)));
            _history[_at] = _history[_at + n] = mixed;
            _at = (_at + 1) % n;
            std::complex<float> sum{};
            const std::complex<float>* h = &_history[_at];
            for (std::size_t t = 0; t < n; ++t) sum += _taps[t] * h[t];
            const std::complex<float> turn = sum * std::conj(_last);
            _last = sum;
            const double hz = 1900.0 + std::atan2(turn.imag(), turn.real()) * _rate / (2.0 * std::numbers::pi);
            _total += std::clamp((hz - 1500.0) / 800.0, 0.0, 1.0);
            ++_count;
            if (++_position < perPoint) continue;
            _position -= perPoint;
            _line.push_back(static_cast<std::uint8_t>(std::lround(255.0 * _total / _count)));
            _total = 0.0;
            _count = 0;
            if (_line.size() == kWidth) {
                lines.push_back(std::move(_line));
                _line.clear();
            }
        }
    }

private:
    double _rate;
    std::vector<float> _taps;
    std::vector<std::complex<float>> _history;
    std::size_t _at = 0;
    double _angle = 0.0;
    std::complex<float> _last{};
    double _ppm = 0.0;
    double _position = 0.0;
    double _total = 0.0;
    int _count = 0;
    std::vector<std::uint8_t> _line;
};

} // namespace hl2::hf
