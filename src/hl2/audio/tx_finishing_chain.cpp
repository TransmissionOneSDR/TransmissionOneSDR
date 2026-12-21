#include "hl2/audio/tx_finishing_chain.hpp"

namespace hl2::audio {

TxFinishingChain::TxFinishingChain(double sampleRate) : _pop(sampleRate), _deEsser(sampleRate), _exciter(sampleRate), _reverb(sampleRate), _outputLimiter(sampleRate) {}

void TxFinishingChain::Process(std::span<float> buf) {
    if (_popEnabled) _pop.Process(buf);
    if (_deEsserEnabled) _deEsser.Process(buf);
    if (_exciterEnabled) _exciter.Process(buf);
    if (_reverbEnabled) _reverb.Process(buf);
    if (_exciterEnabled || _reverbEnabled) _outputLimiter.Process(buf);   // what they add to the dry voice: keep the peaks inside full scale
}

} // namespace hl2::audio
