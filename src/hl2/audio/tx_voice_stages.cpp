#include "hl2/audio/tx_voice_stages.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::audio {

namespace {
float TimeConstantToCoeff(double sampleRate, double timeMs) { return static_cast<float>(std::exp(-1.0 / (sampleRate * (timeMs / 1000.0)))); }
}  // namespace

// ---------------------------------------------------------------------------------------------------------------- pop filter
TxPopFilter::TxPopFilter(double sampleRate)
    : _sampleRate(sampleRate), _threshold(static_cast<float>(std::pow(10.0, -24.0 / 20.0))), _attack(TimeConstantToCoeff(sampleRate, 1.0)), _release(TimeConstantToCoeff(sampleRate, 80.0)) {
    const BiquadCoeffs low = MakeLowpassButterworth2(sampleRate, 130.0);
    _low1.SetCoeffs(low);
    _low2.SetCoeffs(low);
    const BiquadCoeffs hp = MakeHighpassButterworth2(sampleRate, 200.0);
    _hp1.SetCoeffs(hp);
    _hp2.SetCoeffs(hp);
}

void TxPopFilter::SetThresholdDb(double thresholdDb) { _threshold = static_cast<float>(std::pow(10.0, std::clamp(thresholdDb, -60.0, 0.0) / 20.0)); }
void TxPopFilter::SetDepth(double depth) { _depth = static_cast<float>(std::clamp(depth, 0.0, 1.0)); }

void TxPopFilter::Process(std::span<float> samples) {
    for (auto& s : samples) {
        const float low = _low2.ProcessSample(_low1.ProcessSample(s));   // (the detector only: it is never subtracted, a subtraction of a filtered copy would leave a phase-shifted residue)
        const float level = std::abs(low);
        _envelope = level > _envelope ? level + _attack * (_envelope - level) : level + _release * (_envelope - level);   // fast up, slow down
        float target = 1.0f;
        if (_envelope > _threshold) target = std::pow(_threshold / _envelope, _depth);
        const float coeff = target < _gain ? _attack : _release;
        _gain = target + coeff * (_gain - target);
        const float highPassed = _hp2.ProcessSample(_hp1.ProcessSample(s));   // (always run, so it is ready the moment a plosive arrives)
        s = _gain * s + (1.0f - _gain) * highPassed;   // no plosive: the voice as it is; a plosive: the voice with its thump high-passed away
    }
}

}  // namespace hl2::audio
