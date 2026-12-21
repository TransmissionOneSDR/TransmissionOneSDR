#pragma once

#include <string>

#include "hl2/audio/tx_mic_analysis.hpp"

// Plain-words explanations for the TX Mic Wizard's results (2026-10-09, user: "clearer guidance - plain-words explanations of each
// result"). Pure text built from the numbers the wizard already has, so what it says is tested rather than hand-typed into the window.
namespace hl2::audio {

struct MicWizardExplanations {
    std::string micGain;
    std::string leveler;
    std::string cfc;
    std::string compressor;
    std::string dexp;
    std::string noiseReduction;
    std::string deEsser;
    std::string eq;
    std::string overall;   // what to expect after applying (before/after levels) - empty when no preview was made
};

[[nodiscard]] MicWizardExplanations ExplainMicWizardResult(const TxMicAnalysisResult& recording, const TxMicCurrentSettings& current,
                                                           const TxMicSuggestedSettings& suggested);

} // namespace hl2::audio
