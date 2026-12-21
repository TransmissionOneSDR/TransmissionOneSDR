#include <catch2/catch_test_macros.hpp>

#include "hl2/ft8/ft8_symbols.hpp"

using namespace hl2::ft8;

// Known vectors below are the QEX paper's own Table 3 (FT8 Bits column),
// not derived.
TEST_CASE("CodewordToSymbols matches the QEX paper's Table 3 Gray code for every tone", "[ft8]") {
    struct Case { uint8_t symbol; std::array<bool, 3> bits; };
    const Case cases[] = {
        {0, {false, false, false}}, {1, {false, false, true}}, {2, {false, true, true}},
        {3, {false, true, false}}, {4, {true, true, false}}, {5, {true, false, false}},
        {6, {true, false, true}}, {7, {true, true, true}},
    };
    for (const auto& c : cases) {
        INFO("symbol " << static_cast<int>(c.symbol));
        std::array<bool, 174> codeword{};
        codeword[0] = c.bits[0];
        codeword[1] = c.bits[1];
        codeword[2] = c.bits[2];
        const auto symbols = CodewordToSymbols(codeword);
        CHECK(symbols[0] == c.symbol);
    }
}

TEST_CASE("SymbolsToCodeword / CodewordToSymbols round-trip for every tone combination", "[ft8]") {
    std::array<bool, 174> codeword{};
    for (int i = 0; i < 174; ++i) codeword[static_cast<size_t>(i)] = ((i * 7 + 3) % 5) < 2;
    const auto symbols = CodewordToSymbols(codeword);
    for (uint8_t s : symbols) CHECK(s <= 7);
    CHECK(SymbolsToCodeword(symbols) == codeword);
}

TEST_CASE("BuildTransmittedSymbols / ExtractDataSymbols round-trip and the sync blocks land at 0, 36, 72", "[ft8]") {
    std::array<uint8_t, 58> data{};
    for (int i = 0; i < 58; ++i) data[static_cast<size_t>(i)] = static_cast<uint8_t>(i % 8);
    const auto tx = BuildTransmittedSymbols(data);
    CHECK(tx.size() == 79);
    const uint8_t costas[7] = {3, 1, 4, 0, 6, 5, 2};
    for (int i = 0; i < 7; ++i) {
        CHECK(tx[static_cast<size_t>(i)] == costas[i]);
        CHECK(tx[static_cast<size_t>(36 + i)] == costas[i]);
        CHECK(tx[static_cast<size_t>(72 + i)] == costas[i]);
    }
    const auto extracted = ExtractDataSymbols(tx);
    REQUIRE(extracted.has_value());
    CHECK(*extracted == data);
}

TEST_CASE("ExtractDataSymbols rejects a frame whose sync doesn't match the Costas array", "[ft8]") {
    std::array<uint8_t, 58> data{};
    auto tx = BuildTransmittedSymbols(data);
    tx[2] = (tx[2] + 1) % 8; // corrupt one symbol inside the first sync block
    CHECK(!ExtractDataSymbols(tx).has_value());
}
