// SPDX-License-Identifier: MIT
// The wide view: the RSP samples at 6.144 MS/s, this works out the spectrum of the whole 5 MHz and brings the samples down to the
// 768 kS/s the rest of the helper takes, so listening goes on as before. Plain C++, no dependencies.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <utility>
#include <vector>

namespace t1sdrplay {

constexpr double kWideRateHz = 6144000.0;
constexpr double kWideSpanHz = 5000000.0;   // the RSP's widest filter below 6 MHz; the rest of the sample rate is its slopes

/// Low-passes and keeps every second I, Q pair. A half-band filter: every other tap is zero and the rest mirror each other, so only
/// a quarter of them are multiplied.
class Halver {
public:
    /// `taps` = 4k + 3 (15, 31, ...); the pass band edge is a quarter of the input rate.
    explicit Halver(int taps) : _taps(static_cast<std::size_t>(taps)), _mid(_taps / 2) {
        constexpr double pi = std::numbers::pi;
        std::vector<double> all(_taps);
        double sum = 0.0;
        for (int n = 0; n < taps; ++n) {
            const double t = n - (taps - 1) / 2.0;
            const double sinc = t == 0.0 ? 0.5 : std::sin(pi * 0.5 * t) / (pi * t);
            const double a = 2.0 * pi * (n + 1) / (taps + 1);
            all[static_cast<std::size_t>(n)] = sinc * (0.42 - 0.5 * std::cos(a) + 0.08 * std::cos(2.0 * a));   // Blackman window
            sum += all[static_cast<std::size_t>(n)];
        }
        _centre = static_cast<float>(all[_mid] / sum);
        for (std::size_t off = 1; off <= _mid; off += 2) _side.push_back(static_cast<float>(all[_mid + off] / sum));
        Reset();
    }
    void Reset() {
        _history.assign((_taps - 1) * 2, 0.0f);
        _odd = false;
    }
    /// Interleaved I, Q in and out.
    void Process(const std::vector<std::int16_t>& in, std::vector<std::int16_t>& out) {
        const std::size_t pairs = in.size() / 2, kept = _history.size();
        _history.resize(kept + pairs * 2);   // the last taps - 1 pairs, then the new ones
        for (std::size_t i = 0; i < pairs * 2; ++i) _history[kept + i] = static_cast<float>(in[i]);
        const auto limit = [](float v) { return static_cast<std::int16_t>(std::clamp(v + (v < 0.0f ? -0.5f : 0.5f), -32768.0f, 32767.0f)); };
        out.clear();
        const std::size_t odd = _odd ? 1 : 0;
        for (std::size_t p = odd ? 0 : 1; p < pairs; p += 2) {
            const float* mid = _history.data() + (p + _mid) * 2;
            float re = _centre * mid[0], im = _centre * mid[1];
            for (std::size_t k = 0; k < _side.size(); ++k) {
                const std::ptrdiff_t off = static_cast<std::ptrdiff_t>(4 * k + 2);   // 1, 3, 5... pairs, as floats
                re += _side[k] * (mid[-off] + mid[off]);
                im += _side[k] * (mid[1 - off] + mid[1 + off]);
            }
            out.push_back(limit(re));
            out.push_back(limit(im));
        }
        _odd = (odd + pairs) % 2 != 0;
        _history.erase(_history.begin(), _history.end() - static_cast<std::ptrdiff_t>(kept));
    }

private:
    std::size_t _taps, _mid;
    float _centre = 0.0f;
    std::vector<float> _side;      // the taps 1, 3, 5... either side of the centre
    std::vector<float> _history;   // interleaved I, Q
    bool _odd = false;             // one input pair is waiting for its partner
};

/// The spectrum of the middle 5 MHz, in dB below full scale, about fifteen times a second.
class WideSpectrum {
public:
    static constexpr int kSize = 4096;
    static constexpr int kAverages = 4;
    static constexpr std::size_t kFrameEvery = static_cast<std::size_t>(kWideRateHz) / 15;

    WideSpectrum() : _window(kSize), _power(kSize, 0.0f), _block(kSize) {
        for (int n = 0; n < kSize; ++n)
            _window[static_cast<std::size_t>(n)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * n / kSize));
        Reset();
    }
    void Reset() {
        std::fill(_power.begin(), _power.end(), 0.0f);
        _fill = 0;
        _done = 0;
        _waited = 0;
    }
    /// Interleaved I, Q at kWideRateHz. True: `db` holds a new frame, lowest frequency first.
    bool Process(const std::vector<std::int16_t>& in, std::vector<float>& db) {
        bool made = false;
        for (std::size_t i = 0; i + 1 < in.size(); i += 2) {
            if (_done == kAverages) {   // enough for this frame: wait for the next one's turn
                if (++_waited < kFrameEvery - kSize * kAverages) continue;
                _done = 0;
                _waited = 0;
            }
            _block[_fill] = std::complex<float>(in[i], in[i + 1]) * _window[_fill];
            if (++_fill < kSize) continue;
            _fill = 0;
            Transform(_block);
            for (std::size_t k = 0; k < kSize; ++k) _power[k] += std::norm(_block[k]);
            if (++_done < kAverages) continue;
            Frame(db);
            std::fill(_power.begin(), _power.end(), 0.0f);
            made = true;
        }
        return made;
    }

private:
    static void Transform(std::vector<std::complex<float>>& a) {
        const std::size_t n = a.size();
        for (std::size_t i = 1, j = 0; i < n; ++i) {
            std::size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(a[i], a[j]);
        }
        for (std::size_t length = 2; length <= n; length <<= 1) {
            const std::complex<float> step = std::polar(1.0f, static_cast<float>(-2.0 * std::numbers::pi / static_cast<double>(length)));
            for (std::size_t from = 0; from < n; from += length) {
                std::complex<float> turn(1.0f, 0.0f);
                for (std::size_t k = 0; k < length / 2; ++k) {
                    const std::complex<float> even = a[from + k], odd = a[from + k + length / 2] * turn;
                    a[from + k] = even + odd;
                    a[from + k + length / 2] = even - odd;
                    turn *= step;
                }
            }
        }
    }
    void Frame(std::vector<float>& db) const {
        const int half = static_cast<int>(kSize * kWideSpanHz / kWideRateHz / 2.0);
        // A full-scale tone reads 0 dB: the window halves the sum.
        const float full = 32768.0f * kSize * 0.5f;
        db.resize(static_cast<std::size_t>(2 * half + 1));
        for (int bin = -half; bin <= half; ++bin) {
            const float power = _power[static_cast<std::size_t>((bin + kSize) % kSize)] / kAverages;
            db[static_cast<std::size_t>(bin + half)] = 10.0f * std::log10(power / (full * full) + 1e-20f);
        }
        // Every zero-IF receiver has a spike at its own centre, which is no station: draw a straight line across it.
        const float left = db[static_cast<std::size_t>(half - 4)], right = db[static_cast<std::size_t>(half + 4)];
        for (int bin = -3; bin <= 3; ++bin) db[static_cast<std::size_t>(half + bin)] = left + (right - left) * static_cast<float>(bin + 4) / 8.0f;
    }

    std::vector<float> _window, _power;
    std::vector<std::complex<float>> _block;
    std::size_t _fill = 0;
    int _done = 0;
    std::size_t _waited = 0;
};

} // namespace t1sdrplay
