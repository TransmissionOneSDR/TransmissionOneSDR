#include "hl2/ft8/ft8_crc.hpp"

namespace hl2::ft8 {

namespace {
// Required protocol constant (FT4/FT8 QEX paper, Section 3: "The CRC
// algorithm uses the polynomial 0x6757... and an initial value of zero").
// This 15-element tap vector is the exact form the protocol's own
// reference algorithm operates on (see this header's own remarks) - every
// FT8-compatible implementation needs the identical vector regardless of
// how its own shift-register code happens to be written.
constexpr std::array<int, 15> kCrcTaps = {1, 1, 0, 0, 1, 1, 1, 0, 1, 0, 1, 0, 1, 1, 1};
} // namespace

uint16_t ComputeCrc14(const std::array<bool, 77>& messageBits) {
    // Message zero-extended to 96 bits (only the first 82 are ever
    // nonzero per the paper, but the reference algorithm's loop bound
    // reaches index 95, so pad the full 96 to stay faithful to it).
    std::array<int, 96> padded{};
    for (int i = 0; i < 77; ++i) padded[i] = messageBits[i] ? 1 : 0;
    // padded[77..95] already zero.

    std::array<int, 15> reg{};
    for (int i = 0; i < 15; ++i) reg[i] = padded[i];

    for (int i = 0; i <= 81; ++i) {
        reg[14] = padded[i + 14];
        const int feedback = reg[0];
        std::array<int, 15> next{};
        for (int k = 0; k < 15; ++k) next[k] = (reg[k] + feedback * kCrcTaps[k]) % 2;
        // Left circular rotate by one: next[1..14] then next[0].
        for (int k = 0; k < 14; ++k) reg[k] = next[k + 1];
        reg[14] = next[0];
    }

    uint16_t crc = 0;
    for (int i = 0; i < 14; ++i) crc = static_cast<uint16_t>((crc << 1) | reg[i]);
    return crc;
}

std::array<bool, 91> AppendCrc14(const std::array<bool, 77>& message) {
    const uint16_t crc = ComputeCrc14(message);
    std::array<bool, 91> out{};
    for (int i = 0; i < 77; ++i) out[static_cast<size_t>(i)] = message[static_cast<size_t>(i)];
    for (int i = 0; i < 14; ++i) out[77 + static_cast<size_t>(i)] = ((crc >> (13 - i)) & 1) != 0;
    return out;
}

std::optional<std::array<bool, 77>> VerifyAndStripCrc14(const std::array<bool, 91>& messagePlusCrc) {
    std::array<bool, 77> message{};
    for (int i = 0; i < 77; ++i) message[static_cast<size_t>(i)] = messagePlusCrc[static_cast<size_t>(i)];
    uint16_t crc = 0;
    for (int i = 0; i < 14; ++i) crc = static_cast<uint16_t>((crc << 1) | (messagePlusCrc[77 + static_cast<size_t>(i)] ? 1 : 0));
    if (ComputeCrc14(message) != crc) return std::nullopt;
    return message;
}

} // namespace hl2::ft8
