#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

// Pure logic behind the Spectrum Insight overlay (2026-10-17, from the "better ways to show the spectrum" research):
// automatic peak markers. No Qt, so it is unit-tested directly.
namespace hl2::gui {

struct InsightPeak {
    size_t index = 0; // position in the dB array
    float db = 0.0f;
};

/// The strongest distinct peaks: local maxima at least `minProminenceDb` above the noise floor (the lower quartile of the
/// trace), no two closer than `minSeparation` points. Strongest first, at most `maxCount`.
inline std::vector<InsightPeak> FindInsightPeaks(const std::vector<float>& dbValues, size_t maxCount, float minProminenceDb = 10.0f) {
    std::vector<InsightPeak> peaks;
    const size_t n = dbValues.size();
    if (n < 8 || maxCount == 0) return peaks;

    std::vector<float> sorted = dbValues;
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(n / 4), sorted.end());
    const float threshold = sorted[n / 4] + minProminenceDb;

    const size_t radius = std::max<size_t>(3, n / 128);
    std::vector<InsightPeak> candidates;
    for (size_t i = radius; i + radius < n; ++i) {
        const float v = dbValues[i];
        if (v < threshold) continue;
        bool isMax = true;
        for (size_t k = i - radius; k <= i + radius && isMax; ++k) {
            if (dbValues[k] > v || (dbValues[k] == v && k < i)) isMax = false; // first of a flat top wins
        }
        if (isMax) candidates.push_back({i, v});
    }
    std::sort(candidates.begin(), candidates.end(), [](const InsightPeak& a, const InsightPeak& b) { return a.db > b.db; });

    const size_t minSeparation = std::max<size_t>(radius * 2, n / 24);
    for (const InsightPeak& c : candidates) {
        bool tooClose = false;
        for (const InsightPeak& p : peaks) {
            const size_t gap = c.index > p.index ? c.index - p.index : p.index - c.index;
            if (gap < minSeparation) { tooClose = true; break; }
        }
        if (tooClose) continue;
        peaks.push_back(c);
        if (peaks.size() >= maxCount) break;
    }
    return peaks;
}

/// Peak hold for the markers: a marker keeps the highest level it has reached for `holdSeconds` (and stays on screen that
/// long after its signal vanishes), then drops to the level the signal has now. A peak that moves a little between frames
/// (within `tolerance` points) is the same marker, so it follows the signal instead of flickering. holdSeconds 0 = no hold:
/// the markers are just the current peaks.
class InsightPeakHold {
public:
    /// One frame's detected peaks in, the markers to draw out (strongest held level first, at most `maxCount`).
    std::vector<InsightPeak> Update(const std::vector<InsightPeak>& peaks, double nowSeconds, double holdSeconds, size_t tolerance,
                                    size_t maxCount) {
        if (holdSeconds <= 0.0) {
            _held.clear();
            std::vector<InsightPeak> out = peaks;
            if (out.size() > maxCount) out.resize(maxCount);
            return out;
        }
        std::vector<bool> matched(_held.size(), false);
        for (const InsightPeak& p : peaks) {
            size_t best = _held.size();
            size_t bestGap = tolerance + 1;
            for (size_t i = 0; i < _held.size(); ++i) {
                const size_t gap = _held[i].peak.index > p.index ? _held[i].peak.index - p.index : p.index - _held[i].peak.index;
                if (gap < bestGap) { best = i; bestGap = gap; }
            }
            if (best == _held.size()) {
                _held.push_back({p, nowSeconds, nowSeconds});
                matched.push_back(true);
                continue;
            }
            Entry& e = _held[best];
            matched[best] = true;
            e.lastSeen = nowSeconds;
            if (p.db >= e.peak.db) {
                e.peak = p; // a new high: move to it and restart the hold
                e.holdStart = nowSeconds;
            } else if (nowSeconds - e.holdStart > holdSeconds) {
                e.peak = p; // the hold ran out: fall to where the signal is now
                e.holdStart = nowSeconds;
            } else {
                e.peak.index = p.index; // keep the held level, follow the signal sideways
            }
        }
        for (size_t i = _held.size(); i-- > 0;) {
            if (i < matched.size() && !matched[i] && nowSeconds - _held[i].lastSeen > holdSeconds) {
                _held.erase(_held.begin() + static_cast<std::ptrdiff_t>(i));
            }
        }
        std::vector<InsightPeak> out;
        for (const Entry& e : _held) out.push_back(e.peak);
        std::sort(out.begin(), out.end(), [](const InsightPeak& a, const InsightPeak& b) { return a.db > b.db; });
        if (out.size() > maxCount) out.resize(maxCount);
        return out;
    }
    void Clear() { _held.clear(); }

private:
    struct Entry {
        InsightPeak peak;
        double holdStart = 0.0; // when the held level was reached
        double lastSeen = 0.0;  // last frame this marker's signal was detected
    };
    std::vector<Entry> _held;
};

} // namespace hl2::gui
