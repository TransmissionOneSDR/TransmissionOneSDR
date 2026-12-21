#include <catch2/catch_test_macros.hpp>

#include "hl2/ft8/ft4_symbols.hpp"
#include "hl2/ft8/ft4_whitening.hpp"

using namespace hl2::ft8;

TEST_CASE("Ft4CodewordToSymbols matches the QEX paper's Table 3 FT4 Gray code for every tone", "[ft4]") {
    struct Case { uint8_t symbol; std::array<bool, 2> bits; };
    const Case cases[] = {
        {0, {false, false}}, {1, {false, true}}, {2, {true, true}}, {3, {true, false}},
    };
    for (const auto& c : cases) {
        INFO("symbol " << static_cast<int>(c.symbol));
        std::array<bool, 174> codeword{};
        codeword[0] = c.bits[0];
        codeword[1] = c.bits[1];
        CHECK(Ft4CodewordToSymbols(codeword)[0] == c.symbol);
        CHECK(Ft4GrayBitsForSymbol(c.symbol) == ((c.bits[0] ? 2 : 0) | (c.bits[1] ? 1 : 0)));
    }
}

TEST_CASE("Ft4SymbolsToCodeword / Ft4CodewordToSymbols round-trip for every tone combination", "[ft4]") {
    std::array<bool, 174> codeword{};
    for (int i = 0; i < 174; ++i) codeword[static_cast<size_t>(i)] = ((i * 11 + 5) % 7) < 3;
    const auto symbols = Ft4CodewordToSymbols(codeword);
    for (uint8_t s : symbols) CHECK(s <= 3);
    CHECK(Ft4SymbolsToCodeword(symbols) == codeword);
}

TEST_CASE("Ft4BuildTransmittedSymbols / Ft4ExtractDataSymbols round-trip with each of S1-S4 at the right position", "[ft4]") {
    std::array<uint8_t, 87> data{};
    for (int i = 0; i < 87; ++i) data[static_cast<size_t>(i)] = static_cast<uint8_t>(i % 4);
    const auto tx = Ft4BuildTransmittedSymbols(data);
    CHECK(tx.size() == 105);
    CHECK(tx[0] == 0);   // leading ramp symbol, tone 0
    CHECK(tx[104] == 0); // trailing ramp symbol, tone 0
    const uint8_t s1[4] = {0, 1, 3, 2};
    const uint8_t s2[4] = {1, 0, 2, 3};
    const uint8_t s3[4] = {2, 3, 1, 0};
    const uint8_t s4[4] = {3, 2, 0, 1};
    for (int i = 0; i < 4; ++i) {
        CHECK(tx[static_cast<size_t>(1 + i)] == s1[i]);
        CHECK(tx[static_cast<size_t>(34 + i)] == s2[i]);
        CHECK(tx[static_cast<size_t>(67 + i)] == s3[i]);
        CHECK(tx[static_cast<size_t>(100 + i)] == s4[i]);
    }

    const auto extracted = Ft4ExtractDataSymbols(tx);
    REQUIRE(extracted.has_value());
    CHECK(*extracted == data);
}

TEST_CASE("Ft4ExtractDataSymbols rejects a frame whose sync doesn't match", "[ft4]") {
    std::array<uint8_t, 87> data{};
    auto tx = Ft4BuildTransmittedSymbols(data);
    tx[2] = (tx[2] + 1) % 4;
    CHECK(!Ft4ExtractDataSymbols(tx).has_value());
}

TEST_CASE("Ft4Whiten is its own inverse (XOR), and is non-trivial (not a no-op)", "[ft4]") {
    std::array<bool, 77> message{};
    for (int i = 0; i < 77; ++i) message[static_cast<size_t>(i)] = (i * 3) % 5 < 2;
    const auto whitened = Ft4Whiten(message);
    CHECK(whitened != message); // the whitening sequence isn't all-zero, so this must change something
    CHECK(Ft4Whiten(whitened) == message);
}

TEST_CASE("Ft4Whiten of the all-zero message equals the whitening sequence itself", "[ft4]") {
    // A direct, from-the-paper known vector: XOR with all-zero is a no-op,
    // so whitening the zero message must equal the pattern verbatim -
    // this is really checking the 77-bit constant was transcribed right,
    // not the XOR logic.
    std::array<bool, 77> zero{};
    const auto whitened = Ft4Whiten(zero);
    const char* expected =
        "0100101001011110100010"
        "0110110100101100001000"
        "1010011110010101010110"
        "11111000101";
    for (int i = 0; i < 77; ++i) {
        INFO("bit " << i);
        CHECK(whitened[static_cast<size_t>(i)] == (expected[i] == '1'));
    }
}
