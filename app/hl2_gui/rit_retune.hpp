#pragma once

#include <cstdint>
#include <optional>

namespace hl2::gui {

/// RIT holds an anchor (the frequency it was switched on at, which RX1 transmits on) and listens at anchor + offset. Anything else
/// showing on the receiver means the operator has retuned: that frequency is the new anchor. No value: not a retune.
inline std::optional<uint32_t> RitRetunedTo(uint32_t receiverHz, uint32_t anchorHz, int offsetHz) {
    const int64_t listening = static_cast<int64_t>(anchorHz) + offsetHz;
    if (static_cast<int64_t>(receiverHz) == (listening < 0 ? 0 : listening)) return std::nullopt;
    return receiverHz;
}

} // namespace hl2::gui
