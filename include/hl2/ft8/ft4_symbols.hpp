#pragma once

#include <array>
#include <cstdint>
#include <optional>

// Original implementation of FT4's channel-symbol mapping and framing
// (2026-10-02). FT4 reuses FT8's CRC, message packing, and (174,91) LDPC
// code entirely unchanged (QEX paper: "FT4 and FT8 use a low density
// parity check (LDPC) block code designed and optimized specifically for
// this application" - one code, shared) - only the symbol layer differs:
// 2 bits/symbol (4 tones, not 8), four different 7->4-tone... actually
// 4-element Costas arrays rather than one, and a 105-symbol frame framed
// by special ramp symbols instead of FT8's raised-cosine amplitude taper.
// All required protocol constants (Table 3 columns 1+3, Section 4's own
// S1-S4 definitions) taken verbatim from the QEX paper, same as ft8_symbols.hpp.
namespace hl2::ft8 {

// Returns the 2-bit Gray code (bits packed as 0b_b0_b1) for channel symbol
// `symbol` (0-3), per the QEX paper's Table 3 FT4 column. Exposed for the
// same reason ft8_symbols.hpp's GrayBitsForSymbol is.
[[nodiscard]] uint8_t Ft4GrayBitsForSymbol(uint8_t symbol);

// Maps a 174-bit LDPC codeword onto 87 channel symbols (tone indices 0-3),
// 2 bits per symbol via FT4's Gray code (QEX paper Table 3, FT4 Bits column).
[[nodiscard]] std::array<uint8_t, 87> Ft4CodewordToSymbols(const std::array<bool, 174>& codeword);
[[nodiscard]] std::array<bool, 174> Ft4SymbolsToCodeword(const std::array<uint8_t, 87>& symbols);

// Assembles the full 105-symbol transmitted sequence: a ramp symbol (tone
// 0), the Costas array S1, 29 data symbols (MA), S2, 29 more (MB), S3, the
// last 29 (MC), S4, and a final ramp symbol - QEX paper Section 4:
// "bn = {R, S1, MA, S2, MB, S3, MC, S4, R}".
[[nodiscard]] std::array<uint8_t, 105> Ft4BuildTransmittedSymbols(const std::array<uint8_t, 87>& dataSymbols);

// Inverse of Ft4BuildTransmittedSymbols. Returns std::nullopt if any of
// the four Costas blocks doesn't exactly match its expected array (see
// ft8_symbols.hpp's ExtractDataSymbols for the same strict-match caveat).
[[nodiscard]] std::optional<std::array<uint8_t, 87>> Ft4ExtractDataSymbols(const std::array<uint8_t, 105>& received);

} // namespace hl2::ft8
