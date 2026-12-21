#include "hl2/wspr/wspr_tx.hpp"

#include "hl2/wspr/wspr_fec.hpp"
#include "hl2/wspr/wspr_modulator.hpp"
#include "hl2/wspr/wspr_symbols.hpp"

namespace hl2::wspr {

std::optional<std::vector<float>> SynthesizeWsprAudio(const WsprMessage& message, float baseFrequencyHz,
                                                          float sampleRateHz, int slowdown) {
    const auto packed = PackWsprAnyMessage(message);
    if (!packed) return std::nullopt;
    const auto encoded = ConvolutionalEncode(ExpandTo81Bits(*packed));
    const auto interleaved = BitReverseInterleave(encoded);
    const auto symbols = CombineWithSync(interleaved);
    return GenerateWsprAudio(symbols, baseFrequencyHz, sampleRateHz, slowdown);
}

} // namespace hl2::wspr
