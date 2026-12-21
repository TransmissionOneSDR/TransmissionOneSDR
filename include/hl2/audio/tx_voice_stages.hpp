#pragma once

#include <span>

#include "hl2/audio/biquad.hpp"

// Pop filter (2026-11-22, user: "add the finishing settings you recommend ... in the TX Mic Wizard"). The one finishing stage T1 did not already have an equivalent of: it takes the thump
// out of plosives ("p", "b") and breath. A detector watches the low band (below about 130 Hz); only while that is much too loud is the voice moved towards a high-passed copy of itself, so
// the rest of the voice is untouched. (A bass cut, a presence lift and a speech processor were tried too and taken out again: the wizard's Bass / Middle / Treble tone sliders and the
// TX Graphic EQ, and the Compressor with CESSB, CFC and the Leveler, already do those jobs.)
// A plain per-sample filter: stateful, one instance per continuous audio stream, in place.
namespace hl2::audio {

class TxPopFilter {
public:
    explicit TxPopFilter(double sampleRate);
    /// The low band (below about 130 Hz) is acted on only when it is louder than this (dBFS); `depth` 0..1 is how hard (1 = the whole excess is taken away).
    void SetThresholdDb(double thresholdDb);
    void SetDepth(double depth);
    void Process(std::span<float> samples);

private:
    double _sampleRate;
    float _threshold;
    float _depth = 0.8f;
    Biquad _low1, _low2;   // the detector: the low band (two cascaded Butterworth low-passes)
    Biquad _hp1, _hp2;     // the high-passed copy the voice moves towards while a plosive is on (about 200 Hz, 24 dB per octave)
    float _envelope = 0.0f;
    float _gain = 1.0f;
    float _attack, _release;
};

}  // namespace hl2::audio
