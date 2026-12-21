#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// When an automatic FT8 / FT4 transmission starts, and how its audio sits in the slot (2026-11-28). The reply depends on what was
// just heard, and decoding that ends around the slot boundary, so the transmitter may wait a moment for it. The message itself
// keeps its place in the slot: it begins 0.5 s in, as these modes expect, and if keying is later than that, the part that should
// already have gone out is left off.
namespace hl2::gui {

constexpr int64_t kFtTxAudioStartMs = 500;
constexpr int64_t kFt8TxLatestStartMs = 1800;  ///< never key later into a slot than this
constexpr int64_t kFt4TxLatestStartMs = 1100;
constexpr int64_t kFtTxStopWaitingMarginMs = 200;  ///< give up waiting this long before that (the scheduler ticks every 100 ms)

enum class FtTxStart { Wait, Send, TooLate };

[[nodiscard]] inline FtTxStart DecideFtTxStart(int64_t msIntoSlot, bool previousSlotDecoded, int64_t latestStartMs) {
    if (msIntoSlot > latestStartMs) return FtTxStart::TooLate;
    if (!previousSlotDecoded && msIntoSlot < latestStartMs - kFtTxStopWaitingMarginMs) return FtTxStart::Wait;
    return FtTxStart::Send;
}

/// The audio to play when keying `msIntoSlot` after the slot began: silence up to 0.5 s, or, when later than that, the message
/// without its first part, faded in so that it does not click.
[[nodiscard]] inline std::vector<float> AlignFtTxAudio(std::vector<float> message, int64_t msIntoSlot, int sampleRate) {
    const int64_t offsetMs = std::max<int64_t>(0, msIntoSlot) - kFtTxAudioStartMs;
    if (offsetMs < 0) {
        message.insert(message.begin(), static_cast<size_t>(-offsetMs * sampleRate / 1000), 0.0f);
    } else if (offsetMs > 0) {
        const size_t skip = std::min(message.size(), static_cast<size_t>(offsetMs * sampleRate / 1000));
        message.erase(message.begin(), message.begin() + static_cast<std::ptrdiff_t>(skip));
        const size_t ramp = std::min(message.size(), static_cast<size_t>(sampleRate / 200));  // 5 ms
        for (size_t i = 0; i < ramp; ++i) message[i] *= static_cast<float>(i) / static_cast<float>(ramp);
    }
    return message;
}

} // namespace hl2::gui
