#include "hl2/audio/tx_exciter.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::audio {
namespace {
constexpr float kBias = 0.35f;   // off-centre on the curve: without it only odd harmonics come out
}

TxExciter::TxExciter(double sampleRate) : _sampleRate(sampleRate) { SetFreqHz(1500.0); }

void TxExciter::SetFreqHz(double freqHz) {
    freqHz = std::clamp(freqHz, 500.0, 6000.0);
    if (freqHz == _freqHz) return;
    _freqHz = freqHz;
    const BiquadCoeffs highpass = MakeHighpassButterworth2(_sampleRate, _freqHz);
    _input.SetCoeffs(highpass);
    _output.SetCoeffs(highpass);
}

void TxExciter::SetDrive(double drive) { _drive = static_cast<float>(std::clamp(drive, 1.0, 20.0)); }

void TxExciter::SetMix(double mix) { _mix = static_cast<float>(std::clamp(mix, 0.0, 1.0)); }

void TxExciter::Process(std::span<float> samples) {
    const float rest = std::tanh(kBias);
    const float scale = 1.0f / std::sqrt(_drive);   // keeps the added level from simply tracking the drive setting
    for (float& s : samples) {
        const float high = _input.ProcessSample(s);
        const float shaped = (std::tanh(_drive * high + kBias) - rest) * scale;
        s += _mix * _output.ProcessSample(shaped);
    }
}

} // namespace hl2::audio
