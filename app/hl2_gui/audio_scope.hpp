#pragma once

// The waveform scope strip's data (2026-11-29, user: a scope view, with Thetis used for ideas only - nothing taken from its code):
// a ring of the latest audio, filled by the audio threads, and the pure rules that turn it into a picture. No Qt here.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <complex>
#include <utility>
#include <mutex>
#include <span>
#include <vector>

namespace hl2::gui {

/// The latest audio, for the scope. Push costs one flag test while no scope is looking.
class AudioScopeBuffer {
public:
    explicit AudioScopeBuffer(std::size_t capacity = 48000) : _ring(std::max<std::size_t>(capacity, 1), 0.0f) {}

    void SetWanted(bool wanted) {
        if (_wanted.exchange(wanted) == wanted || !wanted) return;
        std::lock_guard lock(_mutex);   // switched on: nothing old is shown
        _filled = 0;
        _next = 0;
    }
    [[nodiscard]] bool Wanted() const { return _wanted.load(std::memory_order_relaxed); }

    void Push(std::span<const float> samples) {
        if (!Wanted()) return;
        std::lock_guard lock(_mutex);
        for (const float sample : samples) {
            _ring[_next] = sample;
            _next = (_next + 1) % _ring.size();
        }
        _filled = std::min(_filled + samples.size(), _ring.size());
        _total += samples.size();
    }

    /// Samples ever taken in: it stands still when the audio has stopped.
    [[nodiscard]] std::uint64_t Total() const {
        std::lock_guard lock(_mutex);
        return _total;
    }

    /// Up to `count` of the newest samples, oldest first.
    [[nodiscard]] std::vector<float> Latest(std::size_t count) const {
        std::lock_guard lock(_mutex);
        const std::size_t n = std::min(count, _filled);
        std::vector<float> out(n);
        for (std::size_t i = 0; i < n; ++i) out[i] = _ring[(_next + _ring.size() - n + i) % _ring.size()];
        return out;
    }

private:
    std::atomic<bool> _wanted{false};
    mutable std::mutex _mutex;
    std::vector<float> _ring;
    std::size_t _next = 0;
    std::size_t _filled = 0;
    std::uint64_t _total = 0;
};

/// Where a picture of `window` samples starts, so a steady tone stands still: the latest rising zero crossing that still leaves a
/// whole window after it. With none, the newest window.
[[nodiscard]] inline std::size_t ScopeTriggerStart(std::span<const float> samples, std::size_t window) {
    if (samples.size() <= window) return 0;
    const std::size_t newest = samples.size() - window;
    for (std::size_t i = newest; i > 0; --i)
        if (samples[i - 1] < 0.0f && samples[i] >= 0.0f) return i;
    return newest;
}

struct ScopeColumn {
    float low = 0.0f;
    float high = 0.0f;
};

/// The lowest and highest sample under each screen column, so no peak is skipped however long the window is.
[[nodiscard]] inline std::vector<ScopeColumn> ScopeColumns(std::span<const float> samples, std::size_t columns) {
    std::vector<ScopeColumn> out;
    if (samples.empty() || columns == 0) return out;
    out.reserve(columns);
    const std::size_t n = samples.size();
    for (std::size_t column = 0; column < columns; ++column) {
        const std::size_t lo = std::min(column * n / columns, n - 1);
        // One sample into the next column, so the line has no gaps.
        const std::size_t hi = std::clamp((column + 1) * n / columns + 1, lo + 1, n);
        const auto [low, high] = std::minmax_element(samples.begin() + static_cast<std::ptrdiff_t>(lo),
                                                     samples.begin() + static_cast<std::ptrdiff_t>(hi));
        out.push_back({*low, *high});
    }
    return out;
}

/// The largest level either way, 1.0 = full scale.
[[nodiscard]] inline float ScopePeak(std::span<const float> samples) {
    float peak = 0.0f;
    for (const float sample : samples) peak = std::max(peak, std::fabs(sample));
    return peak;
}

/// The FFT the audio spectrum uses: 4096 samples at 48 kHz, so each step is about 11.7 Hz.
inline constexpr std::size_t kScopeFftSize = 4096;

/// The finer one behind every style: steps of about 5.9 Hz, from twice as long a stretch of audio.
inline constexpr std::size_t kScopeFineFftSize = 8192;

/// The audio spectrum of the newest `n` samples (a power of two; Hann window), as power per step from 0 Hz up to half the sample rate,
/// scaled so a full-scale tone reads 1.0 (0 dB). Empty with fewer samples.
[[nodiscard]] inline std::vector<float> ScopeSpectrumPower(std::span<const float> samples, std::size_t n = kScopeFftSize) {
    if (samples.size() < n) return {};
    constexpr double kTwoPi = 6.283185307179586;
    std::vector<std::complex<double>> work(n);
    double windowSum = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double window = 0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(i) / static_cast<double>(n - 1));
        windowSum += window;
        work[i] = static_cast<double>(samples[samples.size() - n + i]) * window;
    }
    // Radix-2 FFT, in place.
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(work[i], work[j]);
    }
    for (std::size_t length = 2; length <= n; length <<= 1) {
        const std::complex<double> step = std::polar(1.0, -kTwoPi / static_cast<double>(length));
        for (std::size_t start = 0; start < n; start += length) {
            std::complex<double> turn = 1.0;
            for (std::size_t k = 0; k < length / 2; ++k) {
                const std::complex<double> even = work[start + k];
                const std::complex<double> odd = work[start + k + length / 2] * turn;
                work[start + k] = even + odd;
                work[start + k + length / 2] = even - odd;
                turn *= step;
            }
        }
    }
    std::vector<float> power(n / 2);
    const double scale = 2.0 / windowSum;
    for (std::size_t i = 0; i < power.size(); ++i) power[i] = static_cast<float>(std::norm(work[i] * scale));
    return power;
}

[[nodiscard]] inline float ScopePowerDb(float power) { return 10.0f * std::log10(std::max(power, 1.0e-12f)); }

/// The audio frequencies a radio filter passes, from its edges as offsets from the dial (as the spectrum shades them): a sideband
/// filter below the dial is mirrored, and one that straddles it (AM, FM) starts at 0.
[[nodiscard]] inline std::pair<double, double> ScopeAudioPassband(double lowOffsetHz, double highOffsetHz) {
    const double a = std::fabs(lowOffsetHz);
    const double b = std::fabs(highOffsetHz);
    if (lowOffsetHz < 0.0 && highOffsetHz > 0.0) return {0.0, std::max(a, b)};
    return {std::min(a, b), std::max(a, b)};
}

/// How far the peaks stand above the average, in dB, for an envelope (magnitudes). 0 for silence. Heavy compression brings it down.
[[nodiscard]] inline float ScopePeakToAverageDb(std::span<const float> envelope) {
    double sum = 0.0;
    for (const float value : envelope) sum += static_cast<double>(value) * value;
    if (envelope.empty() || sum <= 1.0e-12) return 0.0f;
    const double rms = std::sqrt(sum / static_cast<double>(envelope.size()));
    return static_cast<float>(20.0 * std::log10(ScopePeak(envelope) / rms));
}

/// At or above this a sample counts as clipped.
inline constexpr float kScopeClipLevel = 0.99f;

} // namespace hl2::gui
