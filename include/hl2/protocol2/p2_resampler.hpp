#pragma once

#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>
#include <vector>

#include "hl2/protocol2/p2_packets.hpp"

// Integer-factor interpolator for complex I/Q (2026-10-22). The app's receive path is built for a 192 kHz wire rate;
// a Protocol 2 radio that only offers 48 or 96 ksps (for example the narrow TRX Duo firmware) is brought up to
// 192 kHz here: x4 or x2, polyphase windowed-sinc low-pass (Blackman), unity passband gain. The extra bandwidth is
// of course empty - the spectrum is only as wide as the radio's own rate.
namespace hl2::protocol2 {

class InterpolatingResampler {
public:
    explicit InterpolatingResampler(int factor, int tapsPerPhase = 24) : _factor(factor < 1 ? 1 : factor), _taps(tapsPerPhase < 4 ? 4 : tapsPerPhase) {
        const int length = _factor * _taps;
        _coef.resize(static_cast<size_t>(length));
        const double centre = (length - 1) / 2.0;
        const double cutoff = 0.5 / _factor;   // half the input rate, as a fraction of the output rate
        for (int n = 0; n < length; ++n) {
            const double t = n - centre;
            const double x = 2.0 * cutoff * t;
            const double sinc = (std::abs(t) < 1e-12) ? 2.0 * cutoff : std::sin(std::numbers::pi * x) / (std::numbers::pi * t);
            const double w = 0.42 - 0.5 * std::cos(2.0 * std::numbers::pi * n / (length - 1)) + 0.08 * std::cos(4.0 * std::numbers::pi * n / (length - 1));
            _coef[static_cast<size_t>(n)] = sinc * w * _factor;   // x factor: the zero-stuffing loses that much amplitude
        }
        _history.assign(static_cast<size_t>(_taps), IqSampleF{0.0f, 0.0f});
    }

    [[nodiscard]] int Factor() const noexcept { return _factor; }

    /// Appends _factor output samples per input sample to `out`.
    void Process(std::span<const IqSampleF> in, std::vector<IqSampleF>& out) {
        if (_factor == 1) {
            out.insert(out.end(), in.begin(), in.end());
            return;
        }
        out.reserve(out.size() + in.size() * static_cast<size_t>(_factor));
        for (const IqSampleF& x : in) {
            // newest sample at the front of the history
            _history.insert(_history.begin(), x);
            _history.pop_back();
            for (int phase = 0; phase < _factor; ++phase) {
                double i = 0.0, q = 0.0;
                for (int k = 0; k < _taps; ++k) {
                    const double c = _coef[static_cast<size_t>(phase + k * _factor)];
                    i += c * _history[static_cast<size_t>(k)].i;
                    q += c * _history[static_cast<size_t>(k)].q;
                }
                out.push_back({static_cast<float>(i), static_cast<float>(q)});
            }
        }
    }

private:
    int _factor, _taps;
    std::vector<double> _coef;
    std::vector<IqSampleF> _history;
};

}  // namespace hl2::protocol2
