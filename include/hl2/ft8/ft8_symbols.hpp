#pragma once

#include <array>
#include <cstdint>
#include <optional>

// Original implementation of FT8's channel-symbol mapping and Costas sync
// framing (2026-10-02, continuing the "bring digital modes into our app
// natively" work). The Gray code table and the Costas array values are
// REQUIRED protocol constants, taken verbatim from the QEX paper's Table 3
// and Section 4 ("For FT8 we use the seven-tone sequence 3, 1, 4, 0, 6, 5,
// 2 inserted at the beginning, middle, and end of the transmitted
// waveform").
namespace hl2::ft8 {

// Returns the 3-bit Gray code (bits packed as 0b_b0_b1_b2, MSB first) for
// channel symbol `symbol` (0-7), per the QEX paper's Table 3. Exposed so
// ft8_rx.cpp's soft-LLR computation can group tones by bit value without
// duplicating this required protocol constant.
[[nodiscard]] uint8_t GrayBitsForSymbol(uint8_t symbol);

// Maps a 174-bit LDPC codeword onto 58 channel symbols (tone indices 0-7),
// 3 bits per symbol via FT8's Gray code (QEX paper Table 3).
[[nodiscard]] std::array<uint8_t, 58> CodewordToSymbols(const std::array<bool, 174>& codeword);

// Inverse of CodewordToSymbols. Any symbol value outside 0-7 is undefined
// behavior for the caller to avoid (tone indices always come from a 3-bit
// decode elsewhere in this range).
[[nodiscard]] std::array<bool, 174> SymbolsToCodeword(const std::array<uint8_t, 58>& symbols);

// Assembles the full 79-symbol transmitted sequence: the 7-tone Costas
// array, the first 29 data symbols, the Costas array again, the remaining
// 29 data symbols, and the Costas array a third time.
[[nodiscard]] std::array<uint8_t, 79> BuildTransmittedSymbols(const std::array<uint8_t, 58>& dataSymbols);

// Inverse of BuildTransmittedSymbols. Returns std::nullopt if any of the
// three 7-symbol sync blocks doesn't exactly match the Costas array (a
// real receiver would instead use this mismatch, measured as a sync
// metric, to search over time/frequency offsets - this strict form is for
// a signal already known to be time/frequency aligned).
[[nodiscard]] std::optional<std::array<uint8_t, 58>> ExtractDataSymbols(const std::array<uint8_t, 79>& received);

} // namespace hl2::ft8
