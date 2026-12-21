#include "hl2/ft8/ft4_symbols.hpp"

namespace hl2::ft8 {

namespace {

// Required protocol constants (QEX paper Table 3 "FT4 Bits" column and
// Section 4's own S1-S4 definitions).
constexpr std::array<uint8_t, 4> kSymbolToBits = {0b00, 0b01, 0b11, 0b10};

uint8_t BitsToSymbol(uint8_t bits2) {
    for (uint8_t sym = 0; sym < 4; ++sym) if (kSymbolToBits[sym] == bits2) return sym;
    return 0; // unreachable: kSymbolToBits is a bijection over 0-3.
}

constexpr std::array<uint8_t, 4> kS1 = {0, 1, 3, 2};
constexpr std::array<uint8_t, 4> kS2 = {1, 0, 2, 3};
constexpr std::array<uint8_t, 4> kS3 = {2, 3, 1, 0};
constexpr std::array<uint8_t, 4> kS4 = {3, 2, 0, 1};
constexpr uint8_t kRampTone = 0;

} // namespace

uint8_t Ft4GrayBitsForSymbol(uint8_t symbol) { return kSymbolToBits[symbol]; }

std::array<uint8_t, 87> Ft4CodewordToSymbols(const std::array<bool, 174>& codeword) {
    std::array<uint8_t, 87> symbols{};
    for (size_t i = 0; i < 87; ++i) {
        const uint8_t bits2 = static_cast<uint8_t>((codeword[2 * i] ? 2 : 0) | (codeword[2 * i + 1] ? 1 : 0));
        symbols[i] = BitsToSymbol(bits2);
    }
    return symbols;
}

std::array<bool, 174> Ft4SymbolsToCodeword(const std::array<uint8_t, 87>& symbols) {
    std::array<bool, 174> codeword{};
    for (size_t i = 0; i < 87; ++i) {
        const uint8_t bits2 = kSymbolToBits[symbols[i]];
        codeword[2 * i] = (bits2 & 0b10) != 0;
        codeword[2 * i + 1] = (bits2 & 0b01) != 0;
    }
    return codeword;
}

std::array<uint8_t, 105> Ft4BuildTransmittedSymbols(const std::array<uint8_t, 87>& dataSymbols) {
    std::array<uint8_t, 105> out{};
    size_t pos = 0;
    out[pos++] = kRampTone;
    for (uint8_t s : kS1) out[pos++] = s;
    for (size_t i = 0; i < 29; ++i) out[pos++] = dataSymbols[i];
    for (uint8_t s : kS2) out[pos++] = s;
    for (size_t i = 29; i < 58; ++i) out[pos++] = dataSymbols[i];
    for (uint8_t s : kS3) out[pos++] = s;
    for (size_t i = 58; i < 87; ++i) out[pos++] = dataSymbols[i];
    for (uint8_t s : kS4) out[pos++] = s;
    out[pos++] = kRampTone;
    return out;
}

std::optional<std::array<uint8_t, 87>> Ft4ExtractDataSymbols(const std::array<uint8_t, 105>& received) {
    auto matches = [&](size_t start, const std::array<uint8_t, 4>& costas) {
        for (size_t i = 0; i < 4; ++i) if (received[start + i] != costas[i]) return false;
        return true;
    };
    if (!matches(1, kS1) || !matches(34, kS2) || !matches(67, kS3) || !matches(100, kS4)) return std::nullopt;

    std::array<uint8_t, 87> data{};
    for (size_t i = 0; i < 29; ++i) data[i] = received[5 + i];
    for (size_t i = 0; i < 29; ++i) data[29 + i] = received[38 + i];
    for (size_t i = 0; i < 29; ++i) data[58 + i] = received[71 + i];
    return data;
}

} // namespace hl2::ft8
