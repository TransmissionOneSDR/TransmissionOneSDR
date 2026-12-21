#pragma once

#include <optional>
#include <vector>

#include "hl2/wspr/wspr_message.hpp"

namespace hl2::wspr {

// Full chain: pack -> expand to 81 bits -> convolutional encode -> bit-
// reversal interleave -> combine with sync vector -> rectangular-pulse
// 4-FSK synthesize. Returns std::nullopt if `message` isn't encodable
// (see PackWsprMessage's own remarks on what it rejects).
[[nodiscard]] std::optional<std::vector<float>> SynthesizeWsprAudio(const WsprMessage& message,
                                                                        float baseFrequencyHz, float sampleRateHz, int slowdown = 1);

} // namespace hl2::wspr
