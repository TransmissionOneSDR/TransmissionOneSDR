#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "hl2/jt/jt_message.hpp"

// The error-correcting codes and symbol layouts of JT65 and JT9 (2026-11-01). Our own C++ rewrite, written from reading WSJT-X's `lib` sources (GNU GPL v3, the WSJT
// Development Group, Joe Taylor K1JT et al.): JT65 uses a (63,12) Reed-Solomon code over GF(64) (Phil Karn KA9Q's codec, as WSJT-X's wrapkarn.c drives it); JT9
// uses a rate-1/2, constraint-length-32 convolutional code decoded sequentially (Fano's algorithm, as WSJT-X's fano232.f90). See CREDITS.md.
namespace hl2::jt {

// ---- JT65 ---------------------------------------------------------------------------------------------------------------------------

/// The 63 six-bit symbols JT65 sends for twelve message words (51 parity symbols and the 12 data symbols, in WSJT-X's order).
[[nodiscard]] std::array<int, 63> Jt65ReedSolomonEncode(const MessageWords& words);

/// Reed-Solomon decoding of 63 received symbols (0-63) with optional erasure positions (0-62, in the same order); the twelve words and the number of corrected
/// errors, or nullopt when it is uncorrectable.
struct Jt65Decoded {
    MessageWords words{};
    int errors = 0;
};
[[nodiscard]] std::optional<Jt65Decoded> Jt65ReedSolomonDecode(const std::array<int, 63>& received, const std::vector<int>& erasures = {});

/// JT65's 126 channel symbols for a message: 0 = the sync tone, 2..65 = data symbol + 2 (tone 1 is not used by messages).
[[nodiscard]] std::array<int, 126> Jt65Tones(const MessageWords& words);
/// The 126-element pseudo-random sync vector: 1 where the symbol is a sync tone.
[[nodiscard]] const std::array<int, 126>& Jt65SyncVector();
/// The interleaving applied to the 63 data symbols (out[j + 9 * i] = in[i + 7 * j]) and its inverse.
void Jt65Interleave(std::array<int, 63>& symbols);
void Jt65Deinterleave(std::array<int, 63>& symbols);

// ---- JT9 ----------------------------------------------------------------------------------------------------------------------------

/// JT9's 85 channel tones (0-8) for a message: 16 sync symbols at tone 0 and 69 Gray-coded data symbols at tones 1-8.
[[nodiscard]] std::array<int, 85> Jt9Tones(const MessageWords& words);
/// 1 where JT9's symbol is a sync symbol (tone 0).
[[nodiscard]] const std::array<int, 85>& Jt9SyncVector();

/// The 206 convolutionally coded bits (one per element) for the 72 message bits plus the 31 zero tail bits, before and after JT9's bit-reversal interleaving.
[[nodiscard]] std::array<uint8_t, 206> Jt9EncodeBits(const MessageWords& words);
void Jt9Interleave(std::array<uint8_t, 206>& bits);
void Jt9Deinterleave(std::array<uint8_t, 206>& bits);

/// Sequential (Fano) decoding of 206 soft symbols (0-255, 128 = no information, larger favours a 1): the twelve message words, or nullopt when the search did not
/// finish within `maxCyclesPerBit` cycles per bit (the signal is too weak, or it is not a JT9 message).
struct Jt9Decoded {
    MessageWords words{};
    int metric = 0;
    int cycles = 0;
};
[[nodiscard]] std::optional<Jt9Decoded> Jt9FanoDecode(const std::array<uint8_t, 206>& softBits, int maxCyclesPerBit = 30000);

} // namespace hl2::jt
