#include "hl2/rx888/ddc.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include <emmintrin.h>

namespace hl2::rx888 {

namespace {

constexpr double kStopbandDb = 85.0;
constexpr size_t kChunk = 4096;   // input samples handled at a time (a multiple of 8 x 16 so every stage divides it)
constexpr size_t kOscBlock = 256; // the oscillator is re-seeded exactly from the double-precision phase this often

double BesselI0(double x) {
    double sum = 1.0, term = 1.0;
    const double q = x * x / 4.0;
    for (int k = 1; k < 60; ++k) {
        term *= q / (static_cast<double>(k) * k);
        sum += term;
        if (term < 1e-14 * sum) break;
    }
    return sum;
}

// One FIR decimation stage over split I / Q arrays. The taps are symmetric, so the dot product needs no reversal.
class FirDecimator {
public:
    FirDecimator(int factor, std::vector<float> taps) : _factor(factor), _length(taps.size()) {
        _taps = std::move(taps);
        while (_taps.size() % 4) _taps.push_back(0.0f);
        _bufI.assign(_length - 1, 0.0f);   // start with a silent history
        _bufQ.assign(_length - 1, 0.0f);
    }

    // Takes n input samples and appends the finished outputs to outI / outQ.
    void Process(const float* i, const float* q, size_t n, std::vector<float>& outI, std::vector<float>& outQ) {
        _bufI.insert(_bufI.end(), i, i + n);
        _bufQ.insert(_bufQ.end(), q, q + n);
        const size_t padded = _taps.size();
        size_t pos = 0;
        while (pos + _length <= _bufI.size()) {
            // The padded tail of the taps is zero; the buffer must still be readable that far, so extend it with zeros temporarily.
            if (pos + padded > _bufI.size()) break;
            outI.push_back(Dot(&_bufI[pos], padded));
            outQ.push_back(Dot(&_bufQ[pos], padded));
            pos += static_cast<size_t>(_factor);
        }
        _bufI.erase(_bufI.begin(), _bufI.begin() + static_cast<std::ptrdiff_t>(pos));
        _bufQ.erase(_bufQ.begin(), _bufQ.begin() + static_cast<std::ptrdiff_t>(pos));
    }

private:
    float Dot(const float* x, size_t n) const {
        __m128 a0 = _mm_setzero_ps(), a1 = _mm_setzero_ps();
        const float* t = _taps.data();
        size_t k = 0;
        for (; k + 8 <= n; k += 8) {
            a0 = _mm_add_ps(a0, _mm_mul_ps(_mm_loadu_ps(x + k), _mm_loadu_ps(t + k)));
            a1 = _mm_add_ps(a1, _mm_mul_ps(_mm_loadu_ps(x + k + 4), _mm_loadu_ps(t + k + 4)));
        }
        for (; k + 4 <= n; k += 4) a0 = _mm_add_ps(a0, _mm_mul_ps(_mm_loadu_ps(x + k), _mm_loadu_ps(t + k)));
        a0 = _mm_add_ps(a0, a1);
        alignas(16) float lanes[4];
        _mm_store_ps(lanes, a0);
        return (lanes[0] + lanes[1]) + (lanes[2] + lanes[3]);
    }

    int _factor;
    size_t _length;   // real tap count; the stored vector is padded to a multiple of four
    std::vector<float> _taps;
    std::vector<float> _bufI, _bufQ;
};

} // namespace

std::vector<float> DesignLowPass(double rateHz, double passEdgeHz, double stopEdgeHz, double attenuationDb) {
    const double transition = (stopEdgeHz - passEdgeHz) / rateHz * 2.0 * std::numbers::pi;
    int length = static_cast<int>(std::ceil((attenuationDb - 7.95) / (2.285 * transition))) + 1;
    length = std::max(length, 9);
    if (length % 2 == 0) ++length;
    const double beta = attenuationDb > 50.0 ? 0.1102 * (attenuationDb - 8.7) : 0.5842 * std::pow(attenuationDb - 21.0, 0.4) + 0.07886 * (attenuationDb - 21.0);
    const double cutoff = 0.5 * (passEdgeHz + stopEdgeHz) / rateHz;   // cycles per sample
    const double mid = (length - 1) / 2.0;
    const double i0Beta = BesselI0(beta);
    std::vector<double> h(static_cast<size_t>(length));
    double sum = 0.0;
    for (int n = 0; n < length; ++n) {
        const double t = n - mid;
        const double sinc = std::abs(t) < 1e-12 ? 2.0 * cutoff : std::sin(2.0 * std::numbers::pi * cutoff * t) / (std::numbers::pi * t);
        const double r = t / mid;
        const double w = BesselI0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0Beta;
        h[static_cast<size_t>(n)] = sinc * w;
        sum += h[static_cast<size_t>(n)];
    }
    std::vector<float> out(h.size());
    for (size_t n = 0; n < h.size(); ++n) out[n] = static_cast<float>(h[n] / sum);
    return out;
}

std::optional<DdcPlan> MakeDdcPlan(int adcRateHz) {
    if (adcRateHz <= 0 || adcRateHz % kOutputRateHz != 0) return std::nullopt;
    const int total = adcRateHz / kOutputRateHz;
    if (total % 8 != 0) return std::nullopt;
    const int rest = total / 8;
    if (rest < 2) return std::nullopt;
    int a = 0;   // two factors with a * b = rest, as equal as possible
    for (int f = static_cast<int>(std::sqrt(static_cast<double>(rest))); f >= 2; --f) {
        if (rest % f == 0) { a = f; break; }
    }
    if (a == 0) return std::nullopt;
    DdcPlan plan;
    plan.adcRateHz = adcRateHz;
    plan.stages = {8, rest / a, a};
    std::sort(plan.stages.begin() + 1, plan.stages.end(), std::greater<int>());
    return plan;
}

struct Ddc::Impl {
    DdcPlan plan;
    std::vector<FirDecimator> stages;
    double phase = 0.0;   // radians, kept in [0, 2 pi)
    std::atomic<int> peak{0};   // written by the USB thread, read and reset by TakePeak on another
    std::vector<float> mixI, mixQ;
    std::vector<float> bufI[2], bufQ[2];   // ping-pong between stages
};

Ddc::Ddc(const DdcPlan& plan) : _impl(new Impl) {
    _impl->plan = plan;
    _maxTuneHz = plan.adcRateHz / 2.0;
    double rate = plan.adcRateHz;
    for (int factor : plan.stages) {
        const double outRate = rate / factor;
        // Flat to the passband edge; everything that would fold into it (from outRate - edge up) is rejected.
        _impl->stages.emplace_back(factor, DesignLowPass(rate, kPassbandEdgeHz, outRate - kPassbandEdgeHz, kStopbandDb));
        rate = outRate;
    }
    _impl->mixI.resize(kChunk);
    _impl->mixQ.resize(kChunk);
}

Ddc::~Ddc() { delete _impl; }

int Ddc::TakePeak() {
    return _impl->peak.exchange(0, std::memory_order_relaxed);
}

void Ddc::Process(std::span<const std::int16_t> in, std::vector<hl2::protocol2::IqSampleF>& out) {
    Impl& d = *_impl;
    const double twoPi = 2.0 * std::numbers::pi;
    size_t offset = 0;
    while (offset < in.size()) {
        const size_t n = std::min(kChunk, in.size() - offset);
        const std::int16_t* x = in.data() + offset;
        const double omega = twoPi * _tuneHz.load(std::memory_order_relaxed) / d.plan.adcRateHz;
        const float scale = 2.0f / 32768.0f;   // 2: the real signal's energy is split between +f and -f
        const __m128 vScale = _mm_set1_ps(scale);
        __m128i vMax = _mm_set1_epi16(0), vMin = _mm_set1_epi16(0);
        int blockPeak = 0;

        size_t i = 0;
        while (i < n) {
            const size_t block = std::min(kOscBlock, n - i);
            const size_t quads = block / 4;
            // Exact oscillator values for the four lanes at the block start; the block then steps four samples at a time.
            alignas(16) float c0[4], s0[4];
            for (int k = 0; k < 4; ++k) {
                const double a = d.phase + omega * k;
                c0[k] = static_cast<float>(std::cos(a));
                s0[k] = static_cast<float>(std::sin(a));
            }
            const __m128 c4 = _mm_set1_ps(static_cast<float>(std::cos(4.0 * omega)));
            const __m128 s4 = _mm_set1_ps(static_cast<float>(std::sin(4.0 * omega)));
            __m128 c = _mm_load_ps(c0), s = _mm_load_ps(s0);
            for (size_t q = 0; q < quads; ++q) {
                const __m128i raw = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(x + i + 4 * q));
                vMax = _mm_max_epi16(vMax, raw);
                vMin = _mm_min_epi16(vMin, raw);
                const __m128 v = _mm_mul_ps(_mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(raw, raw), 16)), vScale);
                _mm_storeu_ps(&d.mixI[i + 4 * q], _mm_mul_ps(v, c));                              // I = x cos
                _mm_storeu_ps(&d.mixQ[i + 4 * q], _mm_sub_ps(_mm_setzero_ps(), _mm_mul_ps(v, s)));   // Q = -x sin
                const __m128 nc = _mm_sub_ps(_mm_mul_ps(c, c4), _mm_mul_ps(s, s4));
                const __m128 ns = _mm_add_ps(_mm_mul_ps(s, c4), _mm_mul_ps(c, s4));
                c = nc;
                s = ns;
            }
            for (size_t k = quads * 4; k < block; ++k) {   // the last few samples of an odd-sized block
                const double a = d.phase + omega * static_cast<double>(k);
                const float v = static_cast<float>(x[i + k]) * scale;
                blockPeak = std::max(blockPeak, std::abs(static_cast<int>(x[i + k])));
                d.mixI[i + k] = v * static_cast<float>(std::cos(a));
                d.mixQ[i + k] = -v * static_cast<float>(std::sin(a));
            }
            d.phase = std::fmod(d.phase + omega * static_cast<double>(block), twoPi);
            if (d.phase < 0) d.phase += twoPi;
            i += block;
        }
        alignas(16) std::int16_t maxLanes[8], minLanes[8];
        _mm_store_si128(reinterpret_cast<__m128i*>(maxLanes), vMax);
        _mm_store_si128(reinterpret_cast<__m128i*>(minLanes), vMin);
        for (int k = 0; k < 4; ++k) {   // only the low four lanes carry samples
            blockPeak = std::max(blockPeak, std::max<int>(maxLanes[k], -static_cast<int>(minLanes[k])));
        }
        if (blockPeak > d.peak.load(std::memory_order_relaxed)) d.peak.store(blockPeak, std::memory_order_relaxed);   // only this thread raises it

        // The decimation cascade.
        const float* curI = d.mixI.data();
        const float* curQ = d.mixQ.data();
        size_t count = n;
        int ping = 0;
        for (size_t s = 0; s < d.stages.size(); ++s) {
            d.bufI[ping].clear();
            d.bufQ[ping].clear();
            d.stages[s].Process(curI, curQ, count, d.bufI[ping], d.bufQ[ping]);
            curI = d.bufI[ping].data();
            curQ = d.bufQ[ping].data();
            count = d.bufI[ping].size();
            ping ^= 1;
        }
        for (size_t k = 0; k < count; ++k) out.push_back({curI[k], curQ[k]});
        offset += n;
    }
}

} // namespace hl2::rx888
