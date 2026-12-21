#pragma once

#include <span>

#include "hl2/audio/biquad.hpp"

// voice-finishing chain, stage 3 of 6 - see tx_finishing_chain.hpp's own remarks.
namespace hl2::audio {

/// Split-band de-esser - isolates the sibilance range (a bandpass around
/// centerFreqHz, default 6.5kHz, the classic "ess"/"sh" energy region) via
/// a detector-only bandpass filter, runs an envelope-follower/compressor
/// against just that band, and subtracts the excess (the reduced portion)
/// from the wideband signal. Standard textbook "split-band" de-esser
/// topology (as opposed to a "wideband" de-esser, which ducks the entire
/// signal) - keeps everything outside the sibilance band untouched.
class TxDeEsser {
public:
    explicit TxDeEsser(double sampleRate, double centerFreqHz = 6500.0, double thresholdDb = -24.0,
                        double ratio = 4.0, double attackMs = 2.0, double releaseMs = 40.0);

    void SetCenterFreqHz(double freqHz);
    void SetThresholdDb(double thresholdDb);
    void SetRatio(double ratio);

    /// De-esses `samples` in place. Stateful - one instance per continuous
    /// TX audio stream.
    void Process(std::span<float> samples);

    /// Current gain reduction being applied to the sibilance band, in dB
    /// (0 = none) - for a live meter, same convention as WDSP's own
    /// gain-reduction meters (ALC/CFC/Leveler) this app already displays.
    [[nodiscard]] double GainReductionDb() const { return _lastGainReductionDb; }

private:
    double _sampleRate;
    double _centerFreqHz;
    float _thresholdLinear;
    double _ratio;
    float _attackCoeff;
    float _releaseCoeff;
    Biquad _detectorFilter; // isolates the sibilance band for detection AND for the subtracted excess
    float _envelope = 0.0f;
    float _gainState = 1.0f; // multiplies the detected band before subtracting - 1.0 = no reduction
    double _lastGainReductionDb = 0.0;
};

} // namespace hl2::audio
