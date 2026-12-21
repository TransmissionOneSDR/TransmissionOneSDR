#include "hl2/audio/tx_deesser.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::audio {

namespace {
float TimeConstantToCoeff(double sampleRate, double timeMs) {
    return static_cast<float>(std::exp(-1.0 / (sampleRate * (timeMs / 1000.0))));
}
constexpr double kDetectorQ = 2.0; // reasonably tight band around the sibilance center frequency
} // namespace

TxDeEsser::TxDeEsser(double sampleRate, double centerFreqHz, double thresholdDb, double ratio, double attackMs,
                     double releaseMs)
    : _sampleRate(sampleRate), _centerFreqHz(centerFreqHz),
      _thresholdLinear(static_cast<float>(std::pow(10.0, thresholdDb / 20.0))), _ratio(ratio),
      _attackCoeff(TimeConstantToCoeff(sampleRate, attackMs)), _releaseCoeff(TimeConstantToCoeff(sampleRate, releaseMs)) {
    _detectorFilter.SetCoeffs(MakeBandpass(_sampleRate, _centerFreqHz, kDetectorQ));
}

void TxDeEsser::SetCenterFreqHz(double freqHz) {
    _centerFreqHz = freqHz;
    _detectorFilter.SetCoeffs(MakeBandpass(_sampleRate, _centerFreqHz, kDetectorQ));
}

void TxDeEsser::SetThresholdDb(double thresholdDb) {
    _thresholdLinear = static_cast<float>(std::pow(10.0, thresholdDb / 20.0));
}

void TxDeEsser::SetRatio(double ratio) {
    _ratio = ratio;
}

void TxDeEsser::Process(std::span<float> samples) {
    for (auto& s : samples) {
        // Isolate the sibilance band for both detection and the excess
        // that gets subtracted back out - a real bandpass, not a second
        // conceptual signal, so this is only ever an approximation of a
        // true spectral notch (the standard "subtractive" split-band
        // de-esser trick, not requiring a matched complementary filter).
        float band = _detectorFilter.ProcessSample(s);
        float absBand = std::abs(band);

        float targetGain = 1.0f;
        if (absBand > _thresholdLinear) {
            double excessDb = 20.0 * std::log10(static_cast<double>(absBand) / _thresholdLinear);
            double reductionDb = excessDb * (1.0 - 1.0 / _ratio); // standard downward-compressor gain-computer formula
            targetGain = static_cast<float>(std::pow(10.0, -reductionDb / 20.0));
        }
        float coeff = (targetGain < _gainState) ? _attackCoeff : _releaseCoeff;
        _gainState = targetGain + coeff * (_gainState - targetGain);

        s -= band * (1.0f - _gainState);
    }
    // The meter value is only read a few times a second: one log per block instead of one per sample.
    _lastGainReductionDb = (_gainState < 1.0f) ? -20.0 * std::log10(static_cast<double>(_gainState)) : 0.0;
}

} // namespace hl2::audio
