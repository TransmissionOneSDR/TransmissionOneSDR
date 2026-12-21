#pragma once

#include <vector>

#include "hl2/ft8/ft8_message.hpp"

// Decoding every station in a slot (2026-11-28). ft8_rx.hpp / ft4_rx.hpp find the ONE strongest sync pattern; here every likely
// one is listed and each is tried with the same demodulator, LDPC decoder and CRC.
// Signal subtraction (2026-12-08): each decoded station is rebuilt from its message, fitted to the audio and taken out, and what
// is left is searched again, so a weaker station underneath a stronger one can be heard.
namespace hl2::ft8 {

struct SignalDecode {
    StandardMessageFields fields;
    double toneHz = 0.0;       ///< lowest tone's audio frequency
    double startSeconds = 0.0; ///< where the transmission starts, from the start of the audio
    double snrDb = 0.0;        ///< 2500 Hz reference bandwidth
};

struct MultiDecodeOptions {
    double freqMinHz = 200.0;
    double freqMaxHz = 2900.0;
    double freqStepHz = 3.125;
    double startMinSeconds = -1.0; ///< earliest and latest transmission start searched, from the start of the audio
    double startMaxSeconds = 2.0;
    double timeStepSeconds = 0.02;
    int maxCandidates = 200;       ///< how many likely signals are tried, strongest sync first
    int passes = 3;                ///< searches of the audio, each after removing what the last one found; 1 = no subtraction
};

/// Every message decoded from one slot of audio, strongest first, each message once. Empty when there is nothing to decode.
[[nodiscard]] std::vector<SignalDecode> DecodeFt8Signals(const std::vector<float>& audio, float sampleRateHz,
                                                         const MultiDecodeOptions& options);
[[nodiscard]] std::vector<SignalDecode> DecodeFt4Signals(const std::vector<float>& audio, float sampleRateHz,
                                                         const MultiDecodeOptions& options);

} // namespace hl2::ft8
