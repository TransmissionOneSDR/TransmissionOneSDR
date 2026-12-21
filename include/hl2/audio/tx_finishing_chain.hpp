#pragma once

#include <span>

#include "hl2/audio/peak_limiter.hpp"
#include "hl2/audio/tx_deesser.hpp"
#include "hl2/audio/tx_exciter.hpp"
#include "hl2/audio/tx_plate_reverb.hpp"
#include "hl2/audio/tx_voice_stages.hpp"

// Voice finishing (2026-10-09): what is left of the old "voice finishing" chain. The gate, parametric EQ, auto-leveler and multiband compressor
// were dropped because the TX Mic Wizard's own settings (DEXP gate, graphic EQ with tone and low cut, Leveler, CFC, compressor, noise
// reduction) cover them. Two things the wizard does not cover remain: a de-esser (softens harsh "s" sounds) and a plate reverb.
//
// Each stage has its own switch and does nothing while off, so with all of them off Process() is a complete no-op. 2026-11-22: a pop filter (tx_voice_stages.hpp) comes first, then the
// de-esser, then the exciter, then the reverb. When the exciter or reverb is on, a peak limiter follows: what they add to the dry voice could otherwise push peaks past full scale.
//
// Runs on the microphone audio ahead of the WDSP transmit chain, one pass per TxBufferSize chunk, from the TX DSP thread. The class and
// file keep their old name so nothing else had to change.
namespace hl2::audio {

class TxFinishingChain {
public:
    explicit TxFinishingChain(double sampleRate);

    void SetDeEsserEnabled(bool enabled) { _deEsserEnabled = enabled; }
    void SetReverbEnabled(bool enabled) { _reverbEnabled = enabled; }
    void SetExciterEnabled(bool enabled) { _exciterEnabled = enabled; }
    [[nodiscard]] bool IsExciterEnabled() const { return _exciterEnabled; }
    [[nodiscard]] TxExciter& Exciter() { return _exciter; }
    [[nodiscard]] bool IsDeEsserEnabled() const { return _deEsserEnabled; }
    [[nodiscard]] bool IsReverbEnabled() const { return _reverbEnabled; }

    void SetPopFilterEnabled(bool enabled) { _popEnabled = enabled; }
    [[nodiscard]] bool IsPopFilterEnabled() const { return _popEnabled; }
    [[nodiscard]] TxPopFilter& PopFilter() { return _pop; }

    [[nodiscard]] TxDeEsser& DeEsser() { return _deEsser; }
    [[nodiscard]] TxPlateReverb& Reverb() { return _reverb; }

    void Process(std::span<float> buf);

private:
    bool _deEsserEnabled = false;
    bool _reverbEnabled = false;
    bool _popEnabled = false;
    bool _exciterEnabled = false;

    TxPopFilter _pop;

    TxDeEsser _deEsser;
    TxExciter _exciter;
    TxPlateReverb _reverb;
    PeakLimiter _outputLimiter;
};

} // namespace hl2::audio
