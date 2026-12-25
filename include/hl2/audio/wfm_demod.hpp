#pragma once

#include <cmath>
#include <complex>
#include <cstddef>
#include <numbers>
#include <span>
#include <vector>

#include "hl2/rds/decoder.hpp"
#include "hl2/rx888/ddc.hpp"   // DesignLowPass

// Broadcast FM (2026-12-22): 192 kHz I/Q in, 48 kHz audio out. WDSP cannot do this here because it runs at 48 kHz, which cuts
// a station down before it is demodulated. The RDS station name and text are decoded, and, when asked for, the stereo difference (L-R)
// from the 38 kHz subcarrier, locked to the station's 19 kHz pilot.
namespace hl2::audio {

class WfmDemodulator {
public:
    /// `deemphasisSeconds`: 50 us in Europe and most of the world, 75 us in the Americas.
    explicit WfmDemodulator(double deemphasisSeconds = 50e-6)
        : _taps(hl2::rx888::DesignLowPass(192000.0, 15000.0, 19000.0, 60.0)),   // also removes the 19 kHz stereo pilot
          _history(_taps.size() * 2, 0.0f),
          _smooth(static_cast<float>(1.0 - std::exp(-1.0 / (48000.0 * deemphasisSeconds)))),
          _sideHistory(_taps.size() * 2, 0.0f) {}

    /// Appends one audio sample for every four I/Q samples. A station at full deviation (75 kHz) gives about +-0.5.
    /// With `side`, appends (L-R)/2 alongside each sample of `audio`, which is (L+R)/2: zero while no stereo pilot is heard.
    void Process(std::span<const float> i, std::span<const float> q, std::vector<float>& audio, std::vector<float>* side = nullptr) {
        const std::size_t n = _taps.size();
        constexpr float kScale = static_cast<float>(0.5 / (2.0 * std::numbers::pi * 75000.0 / 192000.0));
        for (std::size_t k = 0; k < i.size() && k < q.size(); ++k) {
            const std::complex<float> now(i[k], q[k]);
            const std::complex<float> turn = now * std::conj(_last);
            _last = now;
            const float deviation = std::atan2(turn.imag(), turn.real()) * kScale;
            _rds.Process(deviation);
            _history[_at] = _history[_at + n] = deviation;
            // The pilot: mix 19 kHz down to zero and smooth it hard; what is left says how strong it is and where its phase sits.
            _pilotTurn += kPilotStep;
            if (_pilotTurn > 2.0 * std::numbers::pi) _pilotTurn -= 2.0 * std::numbers::pi;
            const float c = static_cast<float>(std::cos(_pilotTurn));
            const float sn = static_cast<float>(std::sin(_pilotTurn));
            _pilotA += kPilotSmooth * (std::complex<float>(deviation * c, -deviation * sn) - _pilotA);
            _pilotB += kPilotSmooth * (_pilotA - _pilotB);
            const float strength = std::abs(_pilotB);
            _stereo = strength > (_stereo ? 0.006f : 0.009f);
            float difference = 0.0f;
            if (_stereo) {
                // pilot = sin(turn + a), and arg(_pilotB) = a - 90 degrees. The subcarrier is sin(2 (turn + a)) = -sin(2 turn + 2 arg).
                const std::complex<float> u = _pilotB / strength;
                const std::complex<float> twice = u * u;
                const float sin2 = 2.0f * sn * c;
                const float cos2 = c * c - sn * sn;
                difference = -2.0f * deviation * (sin2 * twice.real() + cos2 * twice.imag());
            }
            _sideHistory[_at] = _sideHistory[_at + n] = difference;
            _at = (_at + 1) % n;
            if (++_count < 4) continue;
            _count = 0;
            float sum = 0.0f;
            const float* h = &_history[_at];   // oldest first; the filter is symmetric
            for (std::size_t t = 0; t < n; ++t) sum += _taps[t] * h[t];
            _level += _smooth * (sum - _level);
            audio.push_back(_level);
            if (side) {
                float other = 0.0f;
                const float* d = &_sideHistory[_at];
                for (std::size_t t = 0; t < n; ++t) other += _taps[t] * d[t];
                _sideLevel += _smooth * (other - _sideLevel);
                side->push_back(_sideLevel);
            }
        }
    }

    [[nodiscard]] hl2::rds::Decoder& Rds() { return _rds; }
    [[nodiscard]] bool StereoHeard() const { return _stereo; }

private:
    hl2::rds::Decoder _rds;
    std::vector<float> _taps;
    std::vector<float> _history;
    std::size_t _at = 0;
    int _count = 0;
    std::complex<float> _last{1.0f, 0.0f};
    float _smooth;
    float _level = 0.0f;
    static constexpr double kPilotStep = 2.0 * std::numbers::pi * 19000.0 / 192000.0;
    static constexpr float kPilotSmooth = 0.0033f;   // about 100 Hz at 192 kHz
    double _pilotTurn = 0.0;
    std::complex<float> _pilotA{0.0f, 0.0f}, _pilotB{0.0f, 0.0f};
    std::vector<float> _sideHistory;
    float _sideLevel = 0.0f;
    bool _stereo = false;
};

} // namespace hl2::audio
