#pragma once

#include <cstdint>

namespace hl2::gui {

// What each transmitting radio's hardware covers (2026-12-22, user: the Hermes must not transmit on frequencies it does not have). The
// receive limit in Settings can be raised far above this; transmit is held here whatever it says.
inline constexpr uint32_t kHl2HighestTxHz = 38'400'000;       // half the HL2's 76.8 MHz converter clock
inline constexpr uint32_t kProtocol2HighestTxHz = 61'440'000; // half the 122.88 MHz clock of an ANAN and the like
inline constexpr uint32_t kLowestTxHz = 100'000;

/// True when `hz` may be transmitted on a radio covering up to `highestHz`. 0 means no frequency has been set yet.
[[nodiscard]] constexpr bool TxFrequencyAllowed(uint32_t hz, uint32_t highestHz) noexcept { return hz == 0 || (hz >= kLowestTxHz && hz <= highestHz); }

}  // namespace hl2::gui
