#pragma once

#include <span>

#include "hl2/audio/biquad.hpp"

// Exciter for the transmit voice - see tx_finishing_chain.hpp's own remarks.
namespace hl2::audio {

/// Adds brightness by making new harmonics rather than by boosting what is there: the part of the voice above FreqHz is driven
/// into a soft, slightly lopsided curve (which gives even and odd harmonics), high-passed again, and a little of that is added to the
/// untouched voice.
class TxExciter {
public:
    explicit TxExciter(double sampleRate);

    void SetFreqHz(double freqHz);   ///< 500 - 6000; the voice above this feeds the exciter
    void SetDrive(double drive);     ///< 1 - 20; how hard it is driven (more harmonics)
    void SetMix(double mix);         ///< 0 - 1; how much is added. 0 leaves the voice exactly as it was

    /// In place. Stateful - one instance per continuous TX audio stream.
    void Process(std::span<float> samples);

private:
    double _sampleRate;
    double _freqHz = 0.0;
    float _drive = 6.0f;
    float _mix = 0.25f;
    Biquad _input;
    Biquad _output;
};

} // namespace hl2::audio
