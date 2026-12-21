#pragma once

#include <array>
#include <optional>

// Original implementation of the FT8/FT4 (174,91) LDPC forward error
// correction layer (2026-10-02, continuing the "bring digital modes into
// our app natively" work - not a port of WSJT-X or any other existing FT8
// implementation's source). The generator and parity-check matrices
// themselves (see ft8_ldpc.cpp's own remarks) are REQUIRED protocol
// constants - the QEX paper states the code is "defined by two matrices"
// and ships them as public-domain data files (generator.dat, parity.dat)
// specifically so independent implementations can reproduce them exactly;
// using that published data verbatim is necessary for interoperability,
// the same status as the CRC polynomial in ft8_crc.hpp. The encode/decode
// ALGORITHMS built around that data (the matrix multiply, and the min-sum
// belief-propagation decoder) are this implementation's own.
namespace hl2::ft8 {

// Appends the 83 LDPC parity bits to a 91-bit message-plus-CRC word,
// producing the full 174-bit codeword (bits 0-90 are `messagePlusCrc`
// unchanged, bits 91-173 are the computed parity bits).
[[nodiscard]] std::array<bool, 174> EncodeLdpc174(const std::array<bool, 91>& messagePlusCrc);

// True if `codeword` satisfies all 83 parity-check equations (i.e. is a
// valid LDPC codeword). Used both to verify freshly-encoded codewords and
// as the belief-propagation decoder's own convergence test.
[[nodiscard]] bool CheckLdpcParity(const std::array<bool, 174>& codeword);

// Decodes a 174-bit codeword from soft channel log-likelihood ratios (LLR
// convention: positive means bit 0 is more likely, negative means bit 1 is
// more likely; magnitude is confidence) using iterative min-sum belief
// propagation. Returns std::nullopt if no valid codeword is found within
// maxIterations.
[[nodiscard]] std::optional<std::array<bool, 174>> DecodeLdpc174(const std::array<float, 174>& channelLlr,
                                                                   int maxIterations = 50);

} // namespace hl2::ft8
