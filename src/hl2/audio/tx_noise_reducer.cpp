#include "hl2/audio/tx_noise_reducer.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace hl2::audio {

namespace {

using Complex = std::complex<float>;

constexpr float kOverSubtraction = 2.2f;   // take out more than the average noise, since any one slice's noise varies a lot
constexpr float kReleaseSmoothing = 0.5f;  // how slowly a closing gain follows (1 = never closes, 0 = instantly)

// In-place radix-2 FFT of exactly kNoiseFftSize points. `inverse` gives the unscaled inverse transform.
void Fft(std::vector<Complex>& a, bool inverse) {
    static const std::vector<Complex> twiddle = [] {
        std::vector<Complex> w(kNoiseFftSize / 2);
        for (size_t k = 0; k < w.size(); ++k) {
            const double angle = -2.0 * std::numbers::pi * static_cast<double>(k) / kNoiseFftSize;
            w[k] = Complex(static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle)));
        }
        return w;
    }();
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const size_t step = n / len;
        for (size_t i = 0; i < n; i += len) {
            for (size_t k = 0; k < len / 2; ++k) {
                Complex w = twiddle[k * step];
                if (inverse) w = std::conj(w);
                const Complex u = a[i + k];
                const Complex v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}

const std::vector<float>& SqrtHann() {
    static const std::vector<float> w = [] {
        std::vector<float> v(kNoiseFftSize);
        for (int i = 0; i < kNoiseFftSize; ++i) v[static_cast<size_t>(i)] = static_cast<float>(std::sin(std::numbers::pi * i / kNoiseFftSize));
        return v;
    }();
    return w;
}

} // namespace

NoiseProfile LearnNoiseProfile(std::span<const float> noiseSamples) {
    NoiseProfile profile;
    if (noiseSamples.size() < static_cast<size_t>(kNoiseFftSize) * 28) return profile;   // about 0.3 s at 48 kHz
    const auto& window = SqrtHann();
    std::vector<double> sum(kNoiseBins, 0.0);
    std::vector<Complex> buf(kNoiseFftSize);
    int frames = 0;
    int skipped = 0;
    for (size_t start = 0; start + kNoiseFftSize <= noiseSamples.size(); start += kNoiseHop) {
        if (skipped < 2) { ++skipped; continue; }   // let any start-up thump settle
        for (int i = 0; i < kNoiseFftSize; ++i) buf[static_cast<size_t>(i)] = Complex(noiseSamples[start + static_cast<size_t>(i)] * window[static_cast<size_t>(i)], 0.0f);
        Fft(buf, false);
        for (int k = 0; k < kNoiseBins; ++k) sum[static_cast<size_t>(k)] += std::norm(buf[static_cast<size_t>(k)]);
        ++frames;
    }
    if (frames < 8) return profile;
    profile.power.assign(kNoiseBins, 0.0f);
    // Average, then smooth over a few neighbouring bins so one lucky bin does not leave a hole.
    for (int k = 0; k < kNoiseBins; ++k) {
        double acc = 0.0;
        int count = 0;
        for (int d = -2; d <= 2; ++d) {
            const int j = k + d;
            if (j < 0 || j >= kNoiseBins) continue;
            acc += sum[static_cast<size_t>(j)];
            ++count;
        }
        profile.power[static_cast<size_t>(k)] = static_cast<float>(std::max(acc / count / frames, 1e-12));
    }
    return profile;
}

NoiseReducer::NoiseReducer()
    : _window(SqrtHann()),
      _input(kNoiseFftSize, 0.0f),
      _overlap(kNoiseFftSize, 0.0f),
      _previousGain(kNoiseBins, 1.0f),
      _previousPower(kNoiseBins, 0.0f) {}

void NoiseReducer::SetDepthDb(double depthDb) {
    _gainFloor.store(static_cast<float>(std::pow(10.0, -std::clamp(depthDb, 3.0, 30.0) / 20.0)), std::memory_order_relaxed);
}

void NoiseReducer::SetProfile(std::shared_ptr<const NoiseProfile> profile) { _profile.store(std::move(profile)); }

bool NoiseReducer::HasProfile() const {
    const auto p = _profile.load();
    return p && p->Valid();
}

void NoiseReducer::Restart() {
    std::fill(_input.begin(), _input.end(), 0.0f);
    std::fill(_overlap.begin(), _overlap.end(), 0.0f);
    std::fill(_previousGain.begin(), _previousGain.end(), 1.0f);
    std::fill(_previousPower.begin(), _previousPower.end(), 0.0f);
    _outQueue.assign(kNoiseLatencySamples, 0.0f);
    _sinceSlice = 0;
}

void NoiseReducer::Process(std::span<float> block) {
    // Take the profile once for the whole block. SetProfile() (GUI thread) can replace it with nullptr at any moment, so the slice code must
    // never load it again: that second load used to be able to return null and be dereferenced here on the TX thread.
    const auto profile = _profile.load();
    const bool active = Enabled() && profile && profile->Valid();
    if (!active) {
        _wasActive = false;
        return;
    }
    if (!_wasActive) {
        Restart();
        _wasActive = true;
    }
    size_t head = 0;   // read position in _outQueue
    for (float& sample : block) {
        // Slide the input window by one sample (kNoiseFftSize is small; a ring would save little).
        std::copy(_input.begin() + 1, _input.end(), _input.begin());
        _input.back() = sample;
        if (++_sinceSlice == kNoiseHop) {
            _sinceSlice = 0;
            ProcessSlice(*profile);
        }
        sample = head < _outQueue.size() ? _outQueue[head++] : 0.0f;
    }
    _outQueue.erase(_outQueue.begin(), _outQueue.begin() + static_cast<long>(head));
}

void NoiseReducer::ProcessSlice(const NoiseProfile& profile) {
    _sliceBuf.resize(kNoiseFftSize);
    _sliceGain.resize(kNoiseBins);
    _sliceSmooth.resize(kNoiseBins);
    std::vector<Complex>& buf = _sliceBuf;
    for (int i = 0; i < kNoiseFftSize; ++i) buf[static_cast<size_t>(i)] = Complex(_input[static_cast<size_t>(i)] * _window[static_cast<size_t>(i)], 0.0f);
    Fft(buf, false);

    const float floorGain = _gainFloor.load(std::memory_order_relaxed);
    std::vector<float>& gain = _sliceGain;
    for (int k = 0; k < kNoiseBins; ++k) {
        const float power = std::norm(buf[static_cast<size_t>(k)]);
        // Judge each bin on the average of this slice and the last, so a single noisy slice does not open it.
        const float judged = 0.5f * (power + _previousPower[static_cast<size_t>(k)]);
        _previousPower[static_cast<size_t>(k)] = power;
        const float noise = kOverSubtraction * profile.power[static_cast<size_t>(k)];
        float g = judged > noise ? std::sqrt(1.0f - noise / judged) : 0.0f;
        gain[static_cast<size_t>(k)] = std::max(g, floorGain);
    }
    // Smooth across frequency, then let the gain close slowly (it opens at once, so word starts are not clipped).
    std::vector<float>& smooth = _sliceSmooth;
    for (int k = 0; k < kNoiseBins; ++k) {
        const float left = gain[static_cast<size_t>(std::max(k - 1, 0))];
        const float right = gain[static_cast<size_t>(std::min(k + 1, kNoiseBins - 1))];
        smooth[static_cast<size_t>(k)] = 0.25f * left + 0.5f * gain[static_cast<size_t>(k)] + 0.25f * right;
    }
    for (int k = 0; k < kNoiseBins; ++k) {
        float g = smooth[static_cast<size_t>(k)];
        const float previous = _previousGain[static_cast<size_t>(k)];
        if (g < previous) g = kReleaseSmoothing * previous + (1.0f - kReleaseSmoothing) * g;
        g = std::max(g, floorGain);
        _previousGain[static_cast<size_t>(k)] = g;
        buf[static_cast<size_t>(k)] *= g;
        if (k > 0 && k < kNoiseFftSize / 2) buf[static_cast<size_t>(kNoiseFftSize - k)] *= g;   // keep the spectrum conjugate-symmetric
    }
    Fft(buf, true);
    for (int i = 0; i < kNoiseFftSize; ++i) {
        _overlap[static_cast<size_t>(i)] += buf[static_cast<size_t>(i)].real() / static_cast<float>(kNoiseFftSize) * _window[static_cast<size_t>(i)];
    }
    _outQueue.insert(_outQueue.end(), _overlap.begin(), _overlap.begin() + kNoiseHop);
    std::copy(_overlap.begin() + kNoiseHop, _overlap.end(), _overlap.begin());
    std::fill(_overlap.begin() + kNoiseHop, _overlap.end(), 0.0f);
}

std::vector<float> ApplyNoiseReduction(std::span<const float> samples, const NoiseProfile& profile, double depthDb) {
    if (!profile.Valid() || samples.empty()) return std::vector<float>(samples.begin(), samples.end());
    NoiseReducer reducer;
    reducer.SetProfile(std::make_shared<const NoiseProfile>(profile));
    reducer.SetDepthDb(depthDb);
    reducer.SetEnabled(true);
    std::vector<float> padded(samples.begin(), samples.end());
    padded.resize(samples.size() + kNoiseLatencySamples, 0.0f);
    reducer.Process(padded);
    return std::vector<float>(padded.begin() + kNoiseLatencySamples, padded.end());
}

} // namespace hl2::audio
