#pragma once

#include <complex>
#include <cstddef>
#include <span>
#include <vector>

namespace hl2::audio {

/// Which side of the tuned frequency the wanted station occupies.
enum class FitSide { Upper, Lower, Both };

enum class FitStatus {
    Ok,
    NotEnoughData, ///< less than kMinSeconds of receive I/Q was fed in
    TooWeak,       ///< nothing stands far enough above the noise next to the tuned frequency
    NoClearEdge    ///< the signal runs on without a dip (another station on top of it, or interference)
};

struct FitResult {
    FitStatus status = FitStatus::NotEnoughData;
    int widthHz = 0; ///< receive filter width to use; only meaningful with Ok
};

/// What the receive passband holds, for "Auto level" (squelch) and "Auto NR" (2026-12-04).
struct PassbandStats {
    bool valid = false;
    double noiseShare = 0.0; ///< noise power as a part of all the power in the passband, 0 to 1
    double snrDb = 0.0;      ///< how far the station stands above the noise in the passband when it is talking
};

/// Measures how wide the station next to the tuned frequency is (2026-12-03, the "Fit" button): feed a few seconds of raw receive I/Q,
/// then ask for a width. The strongest short-term level of every frequency is kept, so pauses in speech do not narrow the answer.
/// The I/Q uses this program's convention: a station ABOVE the tuned frequency turns at a negative FFT frequency (see slice_bank_tests.cpp).
/// Not thread safe.
class FilterFit {
public:
    static constexpr size_t kFftSize = 4096;
    static constexpr double kMinSeconds = 2.0;

    explicit FilterFit(double sampleRate);

    void Add(std::span<const float> i, std::span<const float> q);

    /// Voice. `shiftHz` is the IF shift in use: the filter, and so the search, is centred that far above the tuned frequency.
    [[nodiscard]] FitResult Measure(FitSide side, double shiftHz = 0.0) const;

    /// CW: the width for a filter centred on the `pitchHz` note (Upper or Lower side) that holds the signal nearest that note, with
    /// room for it to drift. Only signals within kCwReachHz of the note are looked at. Never NoClearEdge.
    static constexpr double kCwReachHz = 300.0;
    static constexpr int kCwMinHz = 250, kCwMaxHz = 800;
    [[nodiscard]] FitResult MeasureCw(FitSide side, double pitchHz, double shiftHz = 0.0) const;

    /// Data modes (DIGU, DIGL): the width that reaches the highest signal in the audio. Unlike voice, gaps between signals (an FT8
    /// band) do not end the search unless they are wide.
    static constexpr int kDataMinHz = 500, kDataMaxHz = 4000;
    [[nodiscard]] FitResult MeasureData(FitSide side, double shiftHz = 0.0) const;

    /// The passband runs from `lowHz` to `highHz` from the tuned frequency (positive = above on the air), IF shift included.
    /// Power within 150 Hz of any offset in `notchedHz` is left out. Not valid with under two seconds of data.
    [[nodiscard]] PassbandStats Stats(double lowHz, double highHz, std::span<const double> notchedHz = {}) const;

    /// Steady narrow carriers ("whistles") between those offsets, strongest first, at most kMostWhistles. Empty with under two
    /// seconds of data. Speech and keyed signals come and go, so they are not taken.
    static constexpr size_t kMostWhistles = 4;
    [[nodiscard]] std::vector<double> Whistles(double lowHz, double highHz) const;

private:
    /// The noise power of one FFT bin, averaged over the time held.
    [[nodiscard]] double NoiseDensity() const;
    [[nodiscard]] double PeakAt(double offsetHz) const;     ///< strongest short-term level of the bin at that offset (on the air)
    [[nodiscard]] double SmoothPeakAt(double offsetHz) const; ///< ... averaged over three bins
    [[nodiscard]] double PeakFloor(double shiftHz) const;   ///< the noise floor of those smoothed levels around the tuned frequency
    [[nodiscard]] bool EnoughData() const;
    [[nodiscard]] double MeanAt(long step) const; ///< mean power `step` bins above the tuned frequency (on the air)
    [[nodiscard]] FitResult MeasureWidth(FitSide side, double shiftHz) const;

    double _sampleRate;
    std::vector<std::vector<float>> _history; ///< every short-term average, oldest first (the newest kMaxHistory of them)
    std::vector<float> _window;
    std::vector<std::complex<float>> _block; ///< raw I/Q waiting for a full FFT block
    size_t _blockFill = 0;
    std::vector<double> _sum;  ///< power of the blocks in the current short-term average
    std::vector<double> _peak; ///< strongest short-term average seen, per FFT bin
    int _blocksInSum = 0;
    size_t _blocks = 0;
};

} // namespace hl2::audio
