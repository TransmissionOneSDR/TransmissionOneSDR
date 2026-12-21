#include "hl2/audio/band_level_meter.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace hl2::audio {

namespace {
constexpr double kDecaySeconds = 0.25;
int64_t NowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
} // namespace

BandLevelMeter::BandLevelMeter(double sampleRate, const std::vector<double>& bandFreqsHz, double q)
    : _sampleRate(sampleRate), _q(q), _count(std::min(bandFreqsHz.size(), kMaxBands)) {
    for (size_t i = 0; i < kMaxBands; ++i) _level[i].store(0.0f);
    for (size_t i = 0; i < _count; ++i) {
        const double f = std::clamp(bandFreqsHz[i], 20.0, sampleRate * 0.45);
        _filters[i].SetCoeffs(MakeBandpass(sampleRate, f, q));
    }
}

void BandLevelMeter::Process(std::span<const float> mono) {
    if (mono.empty() || _count == 0) return;
    std::array<double, kMaxBands> sumSq{};
    for (float x : mono) {
        for (size_t b = 0; b < _count; ++b) {
            const float y = _filters[b].ProcessSample(x);
            sumSq[b] += static_cast<double>(y) * y;
        }
    }
    const double blockSeconds = static_cast<double>(mono.size()) / _sampleRate;
    const float decay = static_cast<float>(std::exp(-blockSeconds / kDecaySeconds));
    for (size_t b = 0; b < _count; ++b) {
        // The band-pass peak gain equals Q, so divide it back out to get roughly the band's own level.
        const float rms = static_cast<float>(std::sqrt(sumSq[b] / static_cast<double>(mono.size())) / _q);
        _level[b].store(std::max(rms, _level[b].load(std::memory_order_relaxed) * decay), std::memory_order_relaxed);
    }
    _lastUpdateNs.store(NowNs(), std::memory_order_relaxed);
}

std::vector<double> BandLevelMeter::LevelsDb() const {
    // If no audio has arrived lately the stored levels are stale: let them fall away by the time since the last block.
    const double idleSeconds = std::max(0.0, static_cast<double>(NowNs() - _lastUpdateNs.load(std::memory_order_relaxed)) * 1e-9);
    const double idleFactor = idleSeconds > 0.1 ? std::exp(-(idleSeconds - 0.1) / kDecaySeconds) : 1.0;
    std::vector<double> out(_count);
    for (size_t b = 0; b < _count; ++b) {
        out[b] = 20.0 * std::log10(static_cast<double>(_level[b].load(std::memory_order_relaxed)) * idleFactor + 1e-5);
    }
    return out;
}

} // namespace hl2::audio
