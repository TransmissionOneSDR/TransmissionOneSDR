#pragma once

#include <array>

// Original implementation of WSPR's forward error correction (2026-10-02)
// - the (162,81) non-recursive convolutional code (K=32, rate 1/2) and the
// bit-reversal interleaver. Required protocol constants (the two 32-bit
// generator polynomials, the exact shift-then-parity-append order, the
// 8-bit-address bit-reversal interleaving rule) come from G4JNT's "The
// WSPR Coding Process" - see wspr_message.hpp's own citation. This is a
// genuinely different FEC family from FT8/FT4's LDPC code (convolutional,
// not a parity-check block code), so nothing here reuses ft8_ldpc.*.
namespace hl2::wspr {

// Zero-extends the 50-bit message to 81 bits (50 data + 31 trailing zeros
// that flush the convolutional encoder's shift registers).
[[nodiscard]] std::array<bool, 81> ExpandTo81Bits(const std::array<bool, 50>& message);

// Encodes 81 input bits into 162 output bits with a rate-1/2, constraint-
// length-32 convolutional code: for each input bit (MSB first), the bit is
// shifted into two 32-bit shift registers, then one parity bit is
// appended from each register in turn (AND with its own generator
// polynomial, then XOR-reduced to a single bit) - see wspr_fec.cpp's own
// remarks for the exact bit-for-bit procedure.
[[nodiscard]] std::array<bool, 162> ConvolutionalEncode(const std::array<bool, 81>& bits);

// Reorders 162 bits by an 8-bit-address bit-reversal permutation (G4JNT's
// own worked examples: address 1 maps to 128, address 13 maps to 176 -
// used directly as this module's own test vectors).
[[nodiscard]] std::array<bool, 162> BitReverseInterleave(const std::array<bool, 162>& bits);

} // namespace hl2::wspr
