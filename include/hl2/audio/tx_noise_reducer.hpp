#pragma once

#include <atomic>
#include <complex>
#include <memory>
#include <span>
#include <vector>

// Transmit noise reduction (2026-10-09, user: "use the captured noise profile to reduce background noise on transmit, not just gate it").
//
// A noise gate only helps between words; this takes the room noise out of the voice itself. The TX Mic Wizard records a few seconds of
// room noise; LearnNoiseProfile() turns that into the average noise power in each frequency bin, and NoiseReducer then, for every short
// slice of microphone audio, turns down the bins where the noise is about as strong as (or stronger than) the signal - classic spectral
// subtraction with a gain floor (the "depth") and smoothing across frequency and time so it does not warble. Our own implementation, no
// third-party code.
//
// It sits on the microphone audio before the rest of the TX chain (and is skipped for synthesized sources such as FT8 or the voice keyer,
// like the finishing chain is). While it is on it delays the audio by kLatencySamples (about 5 ms at 48 kHz).
namespace hl2::audio {

constexpr int kNoiseFftSize = 512;                       // samples per analysis slice
constexpr int kNoiseHop = kNoiseFftSize / 2;             // slices overlap by half
constexpr int kNoiseBins = kNoiseFftSize / 2 + 1;
constexpr int kNoiseLatencySamples = kNoiseFftSize - kNoiseHop;

struct NoiseProfile {
    std::vector<float> power;   // kNoiseBins entries: average noise power per bin (relative units)
    [[nodiscard]] bool Valid() const { return power.size() == kNoiseBins; }
};

/// Average noise power per bin from a recording of the room with nobody speaking. Needs at least about 0.3 s; otherwise the result is invalid.
[[nodiscard]] NoiseProfile LearnNoiseProfile(std::span<const float> noiseSamples);

/// Offline version for a whole recording (the wizard's preview): returns the same length, with the processing delay removed.
[[nodiscard]] std::vector<float> ApplyNoiseReduction(std::span<const float> samples, const NoiseProfile& profile, double depthDb);

class NoiseReducer {
public:
    NoiseReducer();

    void SetEnabled(bool enabled) { _enabled.store(enabled, std::memory_order_relaxed); }
    [[nodiscard]] bool Enabled() const { return _enabled.load(std::memory_order_relaxed); }
    /// How far the noise is turned down at most, 3 to 30 dB.
    void SetDepthDb(double depthDb);
    /// Thread-safe; the audio thread picks the new profile up at its next slice. nullptr or an invalid profile = nothing to subtract.
    void SetProfile(std::shared_ptr<const NoiseProfile> profile);
    [[nodiscard]] bool HasProfile() const;

    /// In place, any length. Does nothing (and adds no delay) while disabled or without a valid profile. Call from one thread only.
    void Process(std::span<float> block);

private:
    void ProcessSlice(const NoiseProfile& profile);   // the profile Process() checked and holds for the whole block (SetProfile may clear _profile at any time)
    void Restart();

    std::atomic<bool> _enabled{false};
    std::atomic<float> _gainFloor{0.25f};
    std::atomic<std::shared_ptr<const NoiseProfile>> _profile;   // the GUI thread replaces it while the TX thread reads it
    bool _wasActive = false;

    std::vector<float> _window;       // sqrt-Hann
    std::vector<float> _input;        // the last kNoiseFftSize input samples (ring, oldest first after Restart)
    std::vector<float> _overlap;      // overlap-add accumulator
    std::vector<float> _outQueue;     // finished output waiting to be handed back
    std::vector<float> _previousGain; // per-bin gain of the previous slice
    std::vector<float> _previousPower;
    // Per-slice scratch kept as members so the real-time TX thread does not allocate three vectors for every slice.
    std::vector<std::complex<float>> _sliceBuf;
    std::vector<float> _sliceGain;
    std::vector<float> _sliceSmooth;
    int _sinceSlice = 0;
};

} // namespace hl2::audio
