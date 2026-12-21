#include "hl2/wdsp/ps_spectrum.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::wdsp {

namespace {
constexpr size_t kMaxAverages = 32;
constexpr size_t kRingSize = PsSpectrum::kFftSize * kMaxAverages;
constexpr double kPi = 3.14159265358979323846;
constexpr float kFloorDb = -140.0f;
constexpr double kDcGuardHz = 200.0;   // the receiver's own centre-frequency spike is ignored when finding the tones and the 0 dB reference
}

PsSpectrum::PsSpectrum(double sampleRateHz) : _sampleRateHz(sampleRateHz), _ring(kRingSize), _db(kFftSize, kFloorDb), _window(kFftSize) {
    for (size_t i = 0; i < kFftSize; ++i) _window[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(kFftSize));   // Hann
}

void PsSpectrum::Push(const std::complex<float>* samples, size_t count) {
    std::lock_guard lock(_mutex);
    for (size_t i = 0; i < count; ++i) {
        _ring[_writePos] = samples[i];
        _writePos = (_writePos + 1) % kRingSize;
    }
    _filled = std::min(kRingSize, _filled + count);
}

void PsSpectrum::Clear() {
    std::lock_guard lock(_mutex);
    _writePos = 0;
    _filled = 0;
}

void PsSpectrum::Fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {   // bit reversal
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double angle = -2.0 * kPi / static_cast<double>(len);
        const std::complex<double> step(std::cos(angle), std::sin(angle));
        for (size_t start = 0; start < n; start += len) {
            std::complex<double> w(1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k) {
                const auto u = a[start + k];
                const auto v = a[start + k + len / 2] * w;
                a[start + k] = u + v;
                a[start + k + len / 2] = u - v;
                w *= step;
            }
        }
    }
}

bool PsSpectrum::Compute(int averages) {
    const size_t wanted = static_cast<size_t>(std::clamp(averages, 1, static_cast<int>(kMaxAverages)));
    std::vector<std::complex<float>> latest;
    {
        std::lock_guard lock(_mutex);
        const size_t windows = std::min(wanted, _filled / kFftSize);
        if (windows == 0) return false;
        const size_t total = windows * kFftSize;
        latest.resize(total);
        size_t pos = (_writePos + kRingSize - total) % kRingSize;   // the newest `total` samples, oldest first
        for (size_t i = 0; i < total; ++i) {
            latest[i] = _ring[pos];
            pos = (pos + 1) % kRingSize;
        }
    }
    const size_t windows = latest.size() / kFftSize;
    std::vector<double> power(kFftSize, 0.0);
    std::vector<std::complex<double>> buffer(kFftSize);
    for (size_t w = 0; w < windows; ++w) {
        for (size_t i = 0; i < kFftSize; ++i) buffer[i] = std::complex<double>(latest[w * kFftSize + i]) * _window[i];
        Fft(buffer);
        for (size_t i = 0; i < kFftSize; ++i) power[i] += std::norm(buffer[i]);
    }
    double peak = 1e-30;
    const size_t guard = static_cast<size_t>(std::ceil(kDcGuardHz / BinHz()));
    for (size_t i = 0; i < kFftSize; ++i) {
        power[i] /= static_cast<double>(windows);
        const bool nearDc = i <= guard || i >= kFftSize - guard;   // unshifted: DC is bin 0
        if (!nearDc) peak = std::max(peak, power[i]);              // 0 dB = the strongest signal, not the receiver's own centre spike
    }
    for (size_t i = 0; i < kFftSize; ++i) {   // fftshift: index 0 = -fs/2
        const size_t src = (i + kFftSize / 2) % kFftSize;
        _db[i] = std::max(kFloorDb, static_cast<float>(10.0 * std::log10(std::max(power[src], 1e-30) / peak)));
    }
    return true;
}

ToneReport PsSpectrum::Analyze(const std::vector<float>& db, double binHz) {
    ToneReport report;
    const size_t n = db.size();
    if (n < 64 || binHz <= 0.0) return report;
    const auto centreIndex = n / 2;
    const auto levelAround = [&](double hz) {   // strongest bin within a few bins of the wanted frequency
        const long centre = static_cast<long>(centreIndex) + std::lround(hz / binHz);
        float best = kFloorDb;
        for (long k = centre - 3; k <= centre + 3; ++k)
            if (k >= 0 && k < static_cast<long>(n)) best = std::max(best, db[static_cast<size_t>(k)]);
        return static_cast<double>(best);
    };
    // The strongest local maximum, then the strongest one at least 300 Hz away from it.
    const long minApart = std::max<long>(3, std::lround(300.0 / binHz));
    const long dcGuard = static_cast<long>(std::ceil(kDcGuardHz / binHz));
    const auto nearDc = [&](size_t k) { return std::labs(static_cast<long>(k) - static_cast<long>(centreIndex)) <= dcGuard; };
    long first = -1;
    for (size_t k = 2; k + 2 < n; ++k) {
        if (nearDc(k)) continue;
        if (db[k] >= db[k - 1] && db[k] >= db[k + 1] && (first < 0 || db[k] > db[static_cast<size_t>(first)])) first = static_cast<long>(k);
    }
    if (first < 0) return report;
    long second = -1;
    for (size_t k = 2; k + 2 < n; ++k) {
        if (nearDc(k) || std::labs(static_cast<long>(k) - first) < minApart) continue;
        if (db[k] >= db[k - 1] && db[k] >= db[k + 1] && (second < 0 || db[k] > db[static_cast<size_t>(second)])) second = static_cast<long>(k);
    }
    if (second < 0) return report;
    if (second < first) std::swap(first, second);
    const double f1 = static_cast<double>(first - static_cast<long>(centreIndex)) * binHz;
    const double f2 = static_cast<double>(second - static_cast<long>(centreIndex)) * binHz;
    const double l1 = db[static_cast<size_t>(first)], l2 = db[static_cast<size_t>(second)];
    if (std::fabs(l1 - l2) > 8.0) return report;   // not a two-tone signal (one tone, or a tone and its own product)
    const double d = f2 - f1;
    const double toneLevel = 0.5 * (l1 + l2);
    report.valid = true;
    report.tone1Hz = f1;
    report.tone2Hz = f2;
    report.toneLevelDb = toneLevel;
    report.imd3LowDbc = levelAround(f1 - d) - toneLevel;
    report.imd3HighDbc = levelAround(f2 + d) - toneLevel;
    report.imd5LowDbc = levelAround(f1 - 2.0 * d) - toneLevel;
    report.imd5HighDbc = levelAround(f2 + 2.0 * d) - toneLevel;
    report.imd7LowDbc = levelAround(f1 - 3.0 * d) - toneLevel;
    report.imd7HighDbc = levelAround(f2 + 3.0 * d) - toneLevel;
    return report;
}

} // namespace hl2::wdsp
