#include "hl2/audio/filter_fit.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <optional>

#include "hl2/ft8/ft8_fft.hpp"

namespace hl2::audio {
namespace {

constexpr int kBlocksPerAverage = 4;      // about 85 ms at 192 kHz: shorter than a syllable, long enough to steady the noise
constexpr double kNoiseSpanHz = 20000.0;  // the noise floor is judged this far each side of the tuned frequency
constexpr double kSignalMinDb = 12.0;     // the station must stand at least this far above the noise
constexpr double kEdgeAboveNoiseDb = 6.0; // its edge is where it comes within this of the noise ...
constexpr double kEdgeBelowPeakDb = 30.0; // ... or has fallen this far below its own strongest part
constexpr double kGapHz = 300.0;          // a dip this wide ends the station, so a neighbour is not taken in
constexpr double kLowEdgeHz = 50.0;       // the low edge of the SSB receive filter (ComputeRxFilterEdges)

constexpr double kSsbMarginHz = 150.0;
constexpr double kSsbLeastReachHz = 500.0; // something that only exists below this is no voice
constexpr double kSsbMinHz = 1800.0, kSsbMaxHz = 6000.0, kSsbSearchHz = 8000.0;   // up to 6 kHz for wide (ESSB) stations
constexpr double kAmMarginHz = 200.0;
constexpr double kAmMinHz = 4000.0, kAmMaxHz = 12000.0, kAmSearchHz = 8000.0;
constexpr double kCwRoomHz = 100.0;        // each side of the signal: its keying, and a little drift
constexpr double kCwOthersBelowDb = 20.0;  // weaker than the strongest near the note by more than this: not taken for the station
constexpr double kDataStartHz = 100.0, kDataGapHz = 1000.0, kDataMarginHz = 150.0;
constexpr double kDataBelowPeakDb = 40.0;  // weak data signals are still wanted

constexpr size_t kMaxHistory = 200;       // about 17 seconds
// Passband statistics and whistles.
constexpr size_t kStatsMinAverages = 24;      // about two seconds
constexpr double kNotchedHalfHz = 150.0;
constexpr double kWhistleAboveNoiseDb = 15.0; // in its quietest tenth of the time
constexpr double kWhistleSteady = 0.25;       // ... which is at least this part of its mean
constexpr double kWhistleAboveSidesDb = 12.0; // ... and stands this far above what is 190 to 375 Hz either side of it

double ToRatio(double db) { return std::pow(10.0, db / 10.0); }

double Percentile(std::vector<double> values, double fraction) {
    const auto at = values.begin() + static_cast<std::ptrdiff_t>(fraction * static_cast<double>(values.size() - 1));
    std::nth_element(values.begin(), at, values.end());
    return *at;
}

} // namespace

FilterFit::FilterFit(double sampleRate)
    : _sampleRate(sampleRate), _window(kFftSize), _block(kFftSize), _sum(kFftSize, 0.0), _peak(kFftSize, 0.0) {
    for (size_t n = 0; n < kFftSize; ++n)
        _window[n] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(n) / kFftSize));
}

void FilterFit::Add(std::span<const float> i, std::span<const float> q) {
    const size_t count = std::min(i.size(), q.size());
    for (size_t n = 0; n < count; ++n) {
        _block[_blockFill] = std::complex<float>(i[n], q[n]);
        if (++_blockFill < kFftSize) continue;
        _blockFill = 0;
        // A constant offset (the receiver's own, or an AM carrier dead on tune) is taken out first: it would leak into the lowest audio.
        std::complex<float> mean{};
        for (const auto& s : _block) mean += s;
        mean /= static_cast<float>(kFftSize);
        std::vector<std::complex<float>> spectrum(kFftSize);
        for (size_t k = 0; k < kFftSize; ++k) spectrum[k] = (_block[k] - mean) * _window[k];
        hl2::ft8::Fft(spectrum);
        for (size_t k = 0; k < kFftSize; ++k) _sum[k] += std::norm(spectrum[k]);
        ++_blocks;
        if (++_blocksInSum < kBlocksPerAverage) continue;
        std::vector<float> average(kFftSize);
        for (size_t k = 0; k < kFftSize; ++k) {
            const double power = _sum[k] / kBlocksPerAverage;
            _peak[k] = std::max(_peak[k], power);
            average[k] = static_cast<float>(power);
        }
        if (_history.size() >= kMaxHistory) _history.erase(_history.begin());
        _history.push_back(std::move(average));
        std::fill(_sum.begin(), _sum.end(), 0.0);
        _blocksInSum = 0;
    }
}

FitResult FilterFit::Measure(FitSide side, double shiftHz) const { return MeasureWidth(side, shiftHz); }

double FilterFit::MeanAt(long step) const {
    const long n = static_cast<long>(kFftSize);
    const auto bin = static_cast<size_t>((-step % n + n) % n); // above on the air = negative FFT frequency
    double total = 0.0;
    for (const auto& average : _history) total += average[bin];
    return _history.empty() ? 0.0 : total / static_cast<double>(_history.size());
}

double FilterFit::NoiseDensity() const {
    const long span = std::lround(kNoiseSpanHz / (_sampleRate / kFftSize));
    std::vector<double> around;
    around.reserve(static_cast<size_t>(2 * span + 1));
    for (long step = -span; step <= span; ++step) around.push_back(MeanAt(step));
    return std::max(Percentile(std::move(around), 0.25), 1e-20);
}

PassbandStats FilterFit::Stats(double lowHz, double highHz, std::span<const double> notchedHz) const {
    if (_history.size() < kStatsMinAverages) return {};
    const double binHz = _sampleRate / kFftSize;
    std::vector<size_t> bins;
    double total = 0.0;
    const long n = static_cast<long>(kFftSize);
    for (long step = std::lround(lowHz / binHz); step <= std::lround(highHz / binHz); ++step) {
        const double hz = static_cast<double>(step) * binHz;
        if (std::any_of(notchedHz.begin(), notchedHz.end(), [&](double at) { return std::abs(at - hz) <= kNotchedHalfHz; })) continue;
        bins.push_back(static_cast<size_t>((-step % n + n) % n));
        total += MeanAt(step);
    }
    if (bins.empty() || total <= 0.0) return {};
    const double noise = NoiseDensity() * static_cast<double>(bins.size());
    std::vector<double> overTime;
    overTime.reserve(_history.size());
    for (const auto& average : _history) {
        double power = 0.0;
        for (const size_t bin : bins) power += average[bin];
        overTime.push_back(power);
    }
    const double talking = Percentile(std::move(overTime), 0.75);
    return {true, std::clamp(noise / total, 0.0, 1.0), 10.0 * std::log10(std::max(talking / noise - 1.0, 0.01))};
}

std::vector<double> FilterFit::Whistles(double lowHz, double highHz) const {
    if (_history.size() < kStatsMinAverages) return {};
    const double binHz = _sampleRate / kFftSize;
    const double noise = NoiseDensity();
    const long n = static_cast<long>(kFftSize);
    struct Found { double power, hz; };
    std::vector<Found> found;
    for (long step = std::lround(std::ceil(lowHz / binHz)); step <= std::lround(std::floor(highHz / binHz)); ++step) {
        const double here = MeanAt(step), below = MeanAt(step - 1), above = MeanAt(step + 1);
        if (here < below || here <= above || here < noise * ToRatio(kWhistleAboveNoiseDb)) continue;
        // The quietest bin on each side, so that a second whistle close by does not hide this one.
        double belowSide = MeanAt(step - 4), aboveSide = MeanAt(step + 4);
        for (long d = 5; d <= 8; ++d) {
            belowSide = std::min(belowSide, MeanAt(step - d));
            aboveSide = std::min(aboveSide, MeanAt(step + d));
        }
        if (here < std::max(belowSide, aboveSide) * ToRatio(kWhistleAboveSidesDb)) continue;
        std::vector<double> overTime;
        overTime.reserve(_history.size());
        const auto bin = static_cast<size_t>((-step % n + n) % n);
        for (const auto& average : _history) overTime.push_back(average[bin]);
        const double quiet = Percentile(std::move(overTime), 0.1);
        if (quiet < noise * ToRatio(kWhistleAboveNoiseDb) || quiet < kWhistleSteady * here) continue;
        // Where between the bins it really is.
        const double a = std::log(std::max(below, 1e-20)), b = std::log(here), c = std::log(std::max(above, 1e-20));
        const double curve = a - 2.0 * b + c;
        const double between = curve < 0.0 ? std::clamp(0.5 * (a - c) / curve, -0.5, 0.5) : 0.0;
        found.push_back({here, (static_cast<double>(step) + between) * binHz});
    }
    std::sort(found.begin(), found.end(), [](const Found& x, const Found& y) { return x.power > y.power; });
    std::vector<double> result;
    for (size_t k = 0; k < found.size() && k < kMostWhistles; ++k) result.push_back(found[k].hz);
    return result;
}

bool FilterFit::EnoughData() const { return static_cast<double>(_blocks * kFftSize) >= kMinSeconds * _sampleRate; }

double FilterFit::PeakAt(double offsetHz) const {
    const long n = static_cast<long>(kFftSize);
    const long bin = std::lround(-offsetHz / (_sampleRate / kFftSize)); // above on the air = negative FFT frequency
    return _peak[static_cast<size_t>((bin % n + n) % n)];
}

double FilterFit::SmoothPeakAt(double offsetHz) const {
    const double binHz = _sampleRate / kFftSize;
    return (PeakAt(offsetHz - binHz) + PeakAt(offsetHz) + PeakAt(offsetHz + binHz)) / 3.0;
}

double FilterFit::PeakFloor(double shiftHz) const {
    const double binHz = _sampleRate / kFftSize;
    std::vector<double> around;
    for (double f = -kNoiseSpanHz; f <= kNoiseSpanHz; f += binHz) around.push_back(SmoothPeakAt(f + shiftHz));
    return std::max(Percentile(std::move(around), 0.25), 1e-20);
}

FitResult FilterFit::MeasureCw(FitSide side, double pitchHz, double shiftHz) const {
    if (!EnoughData()) return {FitStatus::NotEnoughData, 0};
    const double binHz = _sampleRate / kFftSize;
    const double direction = side == FitSide::Lower ? -1.0 : 1.0;
    const double centreHz = direction * pitchHz + shiftHz; // where the filter's middle is, on the air
    const double floor = PeakFloor(shiftHz);
    struct Found { double offsetHz, power; };
    std::vector<Found> found;
    double strongest = 0.0;
    for (double d = -kCwReachHz; d <= kCwReachHz; d += binHz) {
        const double at = centreHz + d;
        const double here = PeakAt(at), below = PeakAt(at - binHz), above = PeakAt(at + binHz);
        if (here < below || here <= above || here < floor * ToRatio(kSignalMinDb)) continue;
        // Where between the bins it really is.
        const double a = std::log(std::max(below, 1e-20)), b = std::log(here), c = std::log(std::max(above, 1e-20));
        const double curve = a - 2.0 * b + c;
        const double between = curve < 0.0 ? std::clamp(0.5 * (a - c) / curve, -0.5, 0.5) : 0.0;
        // `at` is read from the nearest bin: give the offset of that bin, not of `at`.
        const double binAt = static_cast<double>(std::lround(at / binHz)) * binHz;
        found.push_back({binAt + between * binHz - centreHz, here});
        strongest = std::max(strongest, here);
    }
    const Found* nearest = nullptr;
    for (const auto& f : found) {
        if (f.power < strongest / ToRatio(kCwOthersBelowDb)) continue;
        if (!nearest || std::abs(f.offsetHz) < std::abs(nearest->offsetHz)) nearest = &f;
    }
    if (!nearest) return {FitStatus::TooWeak, 0};
    const double width = std::ceil(2.0 * (std::abs(nearest->offsetHz) + kCwRoomHz) / 50.0) * 50.0;
    return {FitStatus::Ok, static_cast<int>(std::clamp(width, static_cast<double>(kCwMinHz), static_cast<double>(kCwMaxHz)))};
}

FitResult FilterFit::MeasureData(FitSide side, double shiftHz) const {
    if (!EnoughData()) return {FitStatus::NotEnoughData, 0};
    const double binHz = _sampleRate / kFftSize;
    const double direction = side == FitSide::Lower ? -1.0 : 1.0;
    const double floor = PeakFloor(shiftHz);
    const auto level = [&](double audioHz) { return SmoothPeakAt(direction * audioHz + shiftHz); };
    double peak = 0.0;
    for (double f = kDataStartHz; f <= kDataMaxHz; f += binHz) peak = std::max(peak, level(f));
    if (peak < floor * ToRatio(kSignalMinDb)) return {FitStatus::TooWeak, 0};
    const double threshold = std::max(floor * ToRatio(kEdgeAboveNoiseDb), peak / ToRatio(kDataBelowPeakDb));
    std::optional<double> last;
    for (double f = kDataStartHz; f <= kDataMaxHz + kDataGapHz; f += binHz) {
        if (level(f) >= threshold) {
            if (!last && f > 3000.0) break;
            if (last && f - *last > kDataGapHz) break;
            last = f;
        }
    }
    if (!last) return {FitStatus::TooWeak, 0};
    if (*last >= kDataMaxHz) return {FitStatus::NoClearEdge, 0};
    const double width = std::ceil((*last - kLowEdgeHz + kDataMarginHz) / 100.0) * 100.0;
    return {FitStatus::Ok, static_cast<int>(std::clamp(width, static_cast<double>(kDataMinHz), static_cast<double>(kDataMaxHz)))};
}

FitResult FilterFit::MeasureWidth(FitSide side, double shiftHz) const {
    if (!EnoughData()) return {FitStatus::NotEnoughData, 0};

    const double binHz = _sampleRate / kFftSize;
    // Level at `offsetHz` from the centre of the search (positive = above on the air), smoothed over three bins.
    const auto level = [&](double offsetHz) {
        const long bin = std::lround(-(offsetHz + shiftHz) / binHz); // above on the air = negative FFT frequency
        double total = 0.0;
        for (long d = -1; d <= 1; ++d) {
            const long n = static_cast<long>(kFftSize);
            total += _peak[static_cast<size_t>(((bin + d) % n + n) % n)];
        }
        return total / 3.0;
    };

    std::vector<double> around;
    for (double f = -kNoiseSpanHz; f <= kNoiseSpanHz; f += binHz) around.push_back(level(f));
    const auto quarter = around.begin() + static_cast<std::ptrdiff_t>(around.size() / 4);
    std::nth_element(around.begin(), quarter, around.end());
    const double floor = std::max(*quarter, 1e-20);

    const bool am = side == FitSide::Both;
    const double searchHz = am ? kAmSearchHz : kSsbSearchHz;
    const double startHz = am ? 150.0 : 100.0; // AM: stay clear of the carrier, which is far stronger than the sidebands

    // How far from the centre the station reaches on one side (direction +1 = above, -1 = below).
    struct Edge { FitStatus status; double hz; };
    const auto edgeOn = [&](double direction) -> Edge {
        double peak = 0.0;
        for (double f = startHz; f <= 3000.0; f += binHz) peak = std::max(peak, level(direction * f));
        if (peak < floor * ToRatio(kSignalMinDb)) return {FitStatus::TooWeak, 0.0};
        const double threshold = std::max(floor * ToRatio(kEdgeAboveNoiseDb), peak / ToRatio(kEdgeBelowPeakDb));
        std::optional<double> last;
        for (double f = startHz; f <= searchHz + kGapHz; f += binHz) {
            if (level(direction * f) >= threshold) {
                if (!last && f > 1500.0) break; // what is there starts too far out to be the tuned station
                last = f;
            } else if (last && f - *last >= kGapHz) {
                break;
            }
        }
        if (!last) return {FitStatus::TooWeak, 0.0};
        if (*last >= searchHz) return {FitStatus::NoClearEdge, 0.0};
        return {FitStatus::Ok, *last};
    };

    const auto rounded = [](double hz, double lowest, double highest) {
        return static_cast<int>(std::clamp(std::ceil(hz / 50.0) * 50.0, lowest, highest));
    };

    if (!am) {
        const Edge edge = edgeOn(side == FitSide::Upper ? 1.0 : -1.0);
        if (edge.status != FitStatus::Ok) return {edge.status, 0};
        if (edge.hz < kSsbLeastReachHz) return {FitStatus::TooWeak, 0};
        return {FitStatus::Ok, rounded(edge.hz - kLowEdgeHz + kSsbMarginHz, kSsbMinHz, kSsbMaxHz)};
    }
    const Edge above = edgeOn(1.0), below = edgeOn(-1.0);
    // A neighbour on one side only spoils that side: the clean one speaks for both.
    double half = 0.0;
    if (above.status == FitStatus::Ok) half = above.hz;
    if (below.status == FitStatus::Ok) half = std::max(half, below.hz);
    if (half == 0.0)
        return {above.status == FitStatus::NoClearEdge || below.status == FitStatus::NoClearEdge ? FitStatus::NoClearEdge
                                                                                                : FitStatus::TooWeak, 0};
    return {FitStatus::Ok, rounded(2.0 * (half + kAmMarginHz), kAmMinHz, kAmMaxHz)};
}

} // namespace hl2::audio
