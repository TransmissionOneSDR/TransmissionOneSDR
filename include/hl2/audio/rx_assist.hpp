#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace hl2::audio {

// The decisions behind "Whistle hunter", "Auto level" (squelch) and "Auto NR" (2026-12-04). Each is fed one measurement of the
// receiver every few seconds (see FilterFit::Stats and FilterFit::Whistles) and says what should change. No radio, no Qt.

/// Which whistles to notch. One is notched when two measurements running hear it, and let go when two running do not.
class WhistleTracker {
public:
    static constexpr double kSameHz = 60.0; ///< sightings this close together are the same whistle
    static constexpr int kSightings = 2;
    static constexpr int kAbsences = 2;
    static constexpr size_t kMost = 4;

    struct Changes {
        std::vector<double> remove; ///< frequencies given earlier in `add`; apply these first
        std::vector<double> add;
    };

    /// `seenHz`: the whistles of this measurement as radio frequencies, strongest first.
    [[nodiscard]] Changes Update(std::span<const double> seenHz);
    /// The operator removed or moved this notch: leave that whistle alone until Reset.
    void Suppress(double hz);
    /// The caller took this notch off itself (it left the passband).
    void Forget(double hz);
    void Reset();

private:
    struct Track {
        double hz = 0.0;
        int seen = 0, missed = 0;
        bool notched = false;
    };
    std::vector<Track> _tracks;
    std::vector<double> _suppressed;
};

/// Keeps a squelch threshold a fixed margin above the noise.
class AutoSquelchLevel {
public:
    static constexpr double kMarginDb = 6.0;
    static constexpr double kStepDb = 1.5; ///< smaller changes are ignored

    void Reset() { _set = false; }
    /// `noiseDb`: the noise in the passband, in the receive meter's units. Returns true when the threshold changed.
    bool Update(double noiseDb);
    [[nodiscard]] bool Has() const { return _set; }
    [[nodiscard]] double ThresholdDb() const { return _thresholdDb; }

private:
    bool _set = false;
    double _thresholdDb = 0.0;
};

/// Which noise reduction Auto NR wants on.
enum class AutoNrKind { None, Nr2, Neural };

/// Noise reduction for weak stations, none for strong ones. The first measurement decides at once; after that a change needs two
/// measurements running that want the same thing, and the gap between the limits stops it going back and forth. With neural noise
/// reduction allowed, a very weak station gets that instead of NR2 (2026-12-15).
class AutoNrDecider {
public:
    // The standard limits, in dB above the noise. The operator may change them (Settings, Expert).
    static constexpr double kOnBelowDb = 15.0;        // NR2 on below this, off above kOffAboveDb
    static constexpr double kOffAboveDb = 22.0;
    static constexpr double kNeuralBelowDb = 8.0;     // neural on below this (when allowed), back to NR2 above kNeuralOffAboveDb
    static constexpr double kNeuralOffAboveDb = 12.0;

    /// New limits. They are kept in order (neural on < neural off <= NR2 on < NR2 off, each at least 1 dB apart), so a silly set of
    /// numbers cannot make it flick back and forth.
    void SetLimits(double nr2OnBelow, double nr2OffAbove, double neuralOnBelow, double neuralOffAbove);

    void Reset();
    /// A new station: the next measurement decides at once. On() holds meanwhile.
    void Restart() {
        _fresh = true;
        _pending = false;
    }
    /// Whether the neural noise reduction may be chosen at all. Switching it off turns a neural choice into NR2 at once.
    void SetNeuralAllowed(bool allowed);
    [[nodiscard]] bool NeuralAllowed() const { return _neuralAllowed; }
    /// Returns true when the choice changed, or was decided for the first time.
    bool Update(double snrDb);
    [[nodiscard]] bool Known() const { return _known; }
    [[nodiscard]] bool On() const { return _kind != AutoNrKind::None; }
    [[nodiscard]] AutoNrKind Kind() const { return _kind; }
    /// What to multiply the operator's own NNR strength by for the latest measurement: 1.0 at the limit where neural NR takes over,
    /// up to 1.4 for the weakest stations and down to 0.8 near the NR2 hand-over. 1.0 before any measurement.
    [[nodiscard]] double NeuralStrengthFactor() const;
    /// The signal-to-noise ratio (dB above the noise) of the latest measurement, once there is one.
    [[nodiscard]] bool HasSnr() const noexcept { return _haveSnr; }
    [[nodiscard]] double SnrDb() const noexcept { return _lastSnrDb; }

private:
    [[nodiscard]] AutoNrKind Wanted(double snrDb, AutoNrKind from) const;
    bool _known = false;
    AutoNrKind _kind = AutoNrKind::None;
    bool _neuralAllowed = false;
    bool _fresh = true;
    bool _pending = false;
    AutoNrKind _pendingKind = AutoNrKind::None;
    double _onBelow = kOnBelowDb, _offAbove = kOffAboveDb, _neuralBelow = kNeuralBelowDb, _neuralOffAbove = kNeuralOffAboveDb;
    double _lastSnrDb = 0.0;
    bool _haveSnr = false;
};

} // namespace hl2::audio
