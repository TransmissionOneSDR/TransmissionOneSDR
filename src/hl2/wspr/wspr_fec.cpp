#include <cstddef>
#include "hl2/wspr/wspr_fec.hpp"

#include <bit>
#include <cstdint>

namespace hl2::wspr {

namespace {
// Required protocol constants (G4JNT: "feedback taps described
// respectively by the 32 bit values 0xF2D05351 and 0xE4613C47").
constexpr uint32_t kPoly0 = 0xF2D05351u;
constexpr uint32_t kPoly1 = 0xE4613C47u;
} // namespace

std::array<bool, 81> ExpandTo81Bits(const std::array<bool, 50>& message) {
    std::array<bool, 81> out{};
    for (size_t i = 0; i < 50; ++i) out[i] = message[i];
    // out[50..80] already false - the 31 trailing zero bits that flush
    // the encoder's shift registers.
    return out;
}

std::array<bool, 162> ConvolutionalEncode(const std::array<bool, 81>& bits) {
    std::array<bool, 162> out{};
    uint32_t reg0 = 0, reg1 = 0;
    size_t pos = 0;
    for (bool bit : bits) {
        // "Shift the next source bit into the LSB of both [Reg 0] and
        // [Reg 1], moving the existing data in each one place left."
        reg0 = (reg0 << 1) | (bit ? 1u : 0u);
        reg1 = (reg1 << 1) | (bit ? 1u : 0u);
        // "Take the contents of [Reg 0], AND with the polynomial,
        // calculate the single-bit parity (XOR), append to the output
        // stream" - then the same for [Reg 1]. This exact order (Reg0's
        // parity bit immediately followed by Reg1's, repeated per input
        // bit) is what G4JNT's own text means by "the two feedback tap
        // positions values are given" order.
        out[pos++] = (std::popcount(reg0 & kPoly0) % 2) != 0;
        out[pos++] = (std::popcount(reg1 & kPoly1) % 2) != 0;
    }
    return out;
}

std::array<bool, 162> BitReverseInterleave(const std::array<bool, 162>& bits) {
    std::array<bool, 162> out{};
    size_t p = 0;
    for (int i = 0; i < 256 && p < 162; ++i) {
        // Bit-reverse the 8-bit address i to get the destination j
        // (G4JNT's own worked examples: i=1 -> j=128, i=13 -> j=176).
        uint8_t src = static_cast<uint8_t>(i);
        uint8_t rev = 0;
        for (int b = 0; b < 8; ++b) {
            rev = static_cast<uint8_t>((rev << 1) | (src & 1));
            src = static_cast<uint8_t>(src >> 1);
        }
        if (rev < 162) out[rev] = bits[p++];
    }
    return out;
}

} // namespace hl2::wspr
