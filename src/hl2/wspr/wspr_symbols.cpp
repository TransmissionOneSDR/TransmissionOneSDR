#include <cstddef>
#include "hl2/wspr/wspr_symbols.hpp"

namespace hl2::wspr {

namespace {
// Required protocol constant: the 162-bit WSPR synchronization vector
// (G4JNT's "The WSPR Coding Process", the table titled "162 bit
// Synchronisation Vector"). Verified against an independently-fetched
// transcription (swharden.com/software/FSKview/wspr/) that matched
// character-for-character, including sharing the same "0.0,0" typo near
// the end of the printed table in both copies - resolved to the 3 zeros
// shown here, the only reading consistent with the protocol's own
// required total of exactly 162 values.
constexpr std::array<bool, 162> kSyncVector = {
    1,1,0,0,0,0,0,0,1,0,0,0,1,1,1,0,0,0,1,0,0,1,0,1,1,1,1,0,0,0,0,0,0,0,1,0,0,1,0,1,
    0,0,0,0,0,0,1,0,1,1,0,0,1,1,0,1,0,0,0,1,1,0,1,0,0,0,0,1,1,0,1,0,1,0,1,0,1,0,0,1,
    0,0,1,0,1,1,0,0,0,1,1,0,1,0,1,0,0,0,1,0,0,0,0,0,1,0,0,1,0,0,1,1,1,0,1,1,0,0,1,1,
    0,1,0,0,0,1,1,1,0,0,0,0,0,1,0,1,0,0,1,1,0,0,0,0,0,0,0,1,1,0,1,0,1,1,0,0,0,1,1,0,
    0,0,
};
} // namespace

std::array<uint8_t, 162> CombineWithSync(const std::array<bool, 162>& interleavedData) {
    std::array<uint8_t, 162> symbols{};
    for (size_t n = 0; n < 162; ++n) {
        symbols[n] = static_cast<uint8_t>((kSyncVector[n] ? 1 : 0) + (interleavedData[n] ? 2 : 0));
    }
    return symbols;
}

const std::array<bool, 162>& WsprSyncVector() { return kSyncVector; }

} // namespace hl2::wspr
