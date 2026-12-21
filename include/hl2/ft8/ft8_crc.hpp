#pragma once

#include <array>
#include <cstdint>
#include <optional>

// Original implementation of the FT8/FT4 protocol's 14-bit message CRC
// (2026-10-01, user: "bring digital modes into our app natively... this
// has to be genuinely our app" - not a port of WSJT-X or any other
// existing FT8 implementation's source). The polynomial (0x6757), the
// 77-bit message length, and the zero-padding convention are REQUIRED
// protocol constants - any FT8-compatible implementation must use the
// identical values to interoperate, the same way a TCP implementation
// must use RFC 793's checksum algorithm. Those constants come from the
// protocol's own public-domain reference material: Franke/Somerville/
// Taylor, "The FT4 and FT8 Communication Protocols", QEX July/Aug 2020
// (https://wsjt.sourceforge.io/FT4_FT8_QEX.pdf), and the companion
// archive the paper itself places in the public domain
// (ft4_ft8_protocols.tgz, linked from the ARRL QEX files page) - see
// that archive's own gen_crc14.f90 for the authors' reference algorithm,
// used here only to derive known-correct test vectors, never ported.
//
// Algorithm: a 15-bit linear feedback shift register over GF(2), seeded
// with the first 15 message bits, then fed the remaining message bits
// (zero-padded out to 96 total) one at a time; each step conditionally
// XORs in the polynomial tap vector and rotates. The result's first 14
// bits are the CRC. This is a standard LFSR-division CRC structure
// (nothing specific to FT8 about the technique itself) parameterized
// with FT8's own required tap vector - see ft8_crc.cpp for the full
// derivation and this module's own tests for oracle-verified vectors.
namespace hl2::ft8 {

[[nodiscard]] uint16_t ComputeCrc14(const std::array<bool, 77>& messageBits);

// Appends ComputeCrc14(message)'s 14 bits (MSB first) to `message`,
// producing the 91-bit "message-plus-CRC word" the paper describes in
// Section 3 - the input EncodeLdpc174 (ft8_ldpc.hpp) expects.
[[nodiscard]] std::array<bool, 91> AppendCrc14(const std::array<bool, 77>& message);

// Inverse of AppendCrc14: splits a 91-bit message-plus-CRC word back into
// its 77-bit message and verifies the trailing 14 bits are exactly
// ComputeCrc14 of it. Returns std::nullopt on a CRC mismatch (the normal
// outcome for a received word carrying uncorrected bit errors).
[[nodiscard]] std::optional<std::array<bool, 77>> VerifyAndStripCrc14(const std::array<bool, 91>& messagePlusCrc);

} // namespace hl2::ft8
