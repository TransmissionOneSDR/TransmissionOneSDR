#pragma once

#include <array>
#include <cstdint>

namespace hl2::wspr {

struct OsdResult {
    std::array<uint8_t, 162> codeword{};   // 0/1 channel bits, in the order the soft symbols were given (before bit-reversal interleaving)
    int hardErrors = 0;                    // how many of the 162 hard decisions the chosen codeword disagrees with
    float distance = 0.0f;                 // reliability-weighted distance to the received word (smaller is a closer match)
};

// Deep decode (2026-10-09): ordered-statistics decoding of the (162,50) WSPR code, the extra decoder WSJT-X adds for very weak signals.
// `symbols` are the deinterleaved soft symbols (0..255, 128 = no information) exactly as handed to the Fano decoder. The decoder sorts
// the bits by reliability, finds a systematic form of the code around the 50 most reliable, and tries flipping the least certain
// of those; `depth` 0..5 widens that search (0 = just the most reliable bits, 5 = up to three flips and the extra pre-processing rules).
// It always returns its best guess, which is often wrong on a hopeless signal - the caller must check the result (see DecodeWsprSlot).
[[nodiscard]] OsdResult OsdDecode(const std::array<uint8_t, 162>& symbols, int depth);

} // namespace hl2::wspr
