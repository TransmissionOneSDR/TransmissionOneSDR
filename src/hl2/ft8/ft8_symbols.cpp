#include "hl2/ft8/ft8_symbols.hpp"

namespace hl2::ft8 {

namespace {

// Required protocol constants (QEX paper Table 3 and Section 4). Index is
// the channel symbol/tone (0-7); value is the 3 message bits it encodes,
// MSB first, matching this codebase's own bit-order convention elsewhere
// (ft8_crc.cpp, ft8_message.cpp).
constexpr std::array<uint8_t, 8> kSymbolToBits = {
    0b000, 0b001, 0b011, 0b010, 0b110, 0b100, 0b101, 0b111,
};

uint8_t BitsToSymbol(uint8_t bits3) {
    for (uint8_t sym = 0; sym < 8; ++sym) if (kSymbolToBits[sym] == bits3) return sym;
    return 0; // unreachable: kSymbolToBits is a bijection over 0-7.
}

constexpr std::array<uint8_t, 7> kCostasArray = {3, 1, 4, 0, 6, 5, 2};

} // namespace

uint8_t GrayBitsForSymbol(uint8_t symbol) { return kSymbolToBits[symbol]; }

std::array<uint8_t, 58> CodewordToSymbols(const std::array<bool, 174>& codeword) {
    std::array<uint8_t, 58> symbols{};
    for (size_t i = 0; i < 58; ++i) {
        const uint8_t bits3 = static_cast<uint8_t>((codeword[3 * i] ? 4 : 0) | (codeword[3 * i + 1] ? 2 : 0) |
                                                     (codeword[3 * i + 2] ? 1 : 0));
        symbols[i] = BitsToSymbol(bits3);
    }
    return symbols;
}

std::array<bool, 174> SymbolsToCodeword(const std::array<uint8_t, 58>& symbols) {
    std::array<bool, 174> codeword{};
    for (size_t i = 0; i < 58; ++i) {
        const uint8_t bits3 = kSymbolToBits[symbols[i]];
        codeword[3 * i] = (bits3 & 0b100) != 0;
        codeword[3 * i + 1] = (bits3 & 0b010) != 0;
        codeword[3 * i + 2] = (bits3 & 0b001) != 0;
    }
    return codeword;
}

std::array<uint8_t, 79> BuildTransmittedSymbols(const std::array<uint8_t, 58>& dataSymbols) {
    std::array<uint8_t, 79> out{};
    size_t pos = 0;
    for (uint8_t s : kCostasArray) out[pos++] = s;
    for (size_t i = 0; i < 29; ++i) out[pos++] = dataSymbols[i];
    for (uint8_t s : kCostasArray) out[pos++] = s;
    for (size_t i = 29; i < 58; ++i) out[pos++] = dataSymbols[i];
    for (uint8_t s : kCostasArray) out[pos++] = s;
    return out;
}

std::optional<std::array<uint8_t, 58>> ExtractDataSymbols(const std::array<uint8_t, 79>& received) {
    auto matchesCostas = [&](size_t start) {
        for (size_t i = 0; i < 7; ++i) if (received[start + i] != kCostasArray[i]) return false;
        return true;
    };
    if (!matchesCostas(0) || !matchesCostas(36) || !matchesCostas(72)) return std::nullopt;

    std::array<uint8_t, 58> data{};
    for (size_t i = 0; i < 29; ++i) data[i] = received[7 + i];
    for (size_t i = 0; i < 29; ++i) data[29 + i] = received[43 + i];
    return data;
}

} // namespace hl2::ft8
