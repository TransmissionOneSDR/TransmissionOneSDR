#include <catch2/catch_test_macros.hpp>

#include <cstring>

#include "hl2/ft8/ft8_ldpc.hpp"

using namespace hl2::ft8;

namespace {
// Bit `i` of a test pattern. Several patterns are shorter than the 91-bit message (85 characters), so the pattern repeats; reading
// bits[i] directly ran past the end of the string literal (found by the address sanitizer, 2026-10-13).
bool PatternBit(const char* bits, int i) {
    const size_t length = std::strlen(bits);
    return length > 0 && bits[static_cast<size_t>(i) % length] == '1';
}

std::array<bool, 91> MakeMessage(const char* bits) {
    std::array<bool, 91> out{};
    for (int i = 0; i < 91; ++i) out[static_cast<size_t>(i)] = PatternBit(bits, i);
    return out;
}

// Converts hard bits to confident channel LLRs (bit 0 -> +4, bit 1 -> -4)
// for feeding into the decoder, with a handful of positions optionally
// corrupted (flipped sign, simulating a wrong noisy observation).
std::array<float, 174> ToConfidentLlr(const std::array<bool, 174>& bits, std::initializer_list<int> corrupt = {}) {
    std::array<float, 174> llr{};
    for (int i = 0; i < 174; ++i) llr[static_cast<size_t>(i)] = bits[static_cast<size_t>(i)] ? -4.0f : 4.0f;
    for (int i : corrupt) llr[static_cast<size_t>(i)] = -llr[static_cast<size_t>(i)];
    return llr;
}
} // namespace

TEST_CASE("EncodeLdpc174 of the all-zero message is the all-zero codeword", "[ft8]") {
    const auto codeword = EncodeLdpc174(MakeMessage(std::string(91, '0').c_str()));
    for (bool b : codeword) CHECK(!b);
    CHECK(CheckLdpcParity(codeword));
}

TEST_CASE("EncodeLdpc174 output always satisfies all 83 parity-check equations", "[ft8]") {
    // Cross-checks the generator matrix (used to encode) against the
    // independently-tabulated parity-check matrix (used to verify) - if
    // either table were mis-transcribed from the reference files, or
    // their column/row conventions mismatched, this would fail.
    const char* patterns[] = {
        "1010101010101010101010101010101010101010101010101010101010101010101010101010101010101",
        "1111111111111111111111111111111111111111111111111111111111111111111111111111111111111",
        "0000000000000000000000000000000000000000000000000000000000000000000000000000000000001",
        "1100110011001100110011001100110011001100110011001100110011001100110011001100110011001",
        "0110100101101001011010010110100101101001011010010110100101101001011010010110100101101",
    };
    for (const char* p : patterns) {
        INFO("pattern " << p);
        const auto codeword = EncodeLdpc174(MakeMessage(p));
        CHECK(CheckLdpcParity(codeword));
        // The message/CRC portion must be carried through unchanged.
        for (int i = 0; i < 91; ++i) CHECK(codeword[static_cast<size_t>(i)] == PatternBit(p, i));
    }
}

TEST_CASE("CheckLdpcParity rejects a codeword with a single bit flipped", "[ft8]") {
    auto codeword = EncodeLdpc174(MakeMessage(std::string(91, '0').c_str()));
    codeword[17] = true;
    CHECK(!CheckLdpcParity(codeword));
}

TEST_CASE("DecodeLdpc174 recovers a clean codeword with zero errors", "[ft8]") {
    const auto codeword = EncodeLdpc174(MakeMessage(
        "1100110011001100110011001100110011001100110011001100110011001100110011001100110011001"));
    const auto decoded = DecodeLdpc174(ToConfidentLlr(codeword));
    REQUIRE(decoded.has_value());
    CHECK(*decoded == codeword);
}

TEST_CASE("DecodeLdpc174 corrects a handful of flipped bits using the other 174-83 of redundancy", "[ft8]") {
    const auto codeword = EncodeLdpc174(MakeMessage(
        "0110100101101001011010010110100101101001011010010110100101101001011010010110100101101"));
    const auto decoded = DecodeLdpc174(ToConfidentLlr(codeword, {3, 40, 91, 150}));
    REQUIRE(decoded.has_value());
    CHECK(*decoded == codeword);
}

TEST_CASE("DecodeLdpc174 gives up (returns nullopt) rather than fabricate a wrong codeword from pure noise", "[ft8]") {
    std::array<float, 174> noise{};
    for (int i = 0; i < 174; ++i) noise[static_cast<size_t>(i)] = (i % 2 == 0) ? 0.05f : -0.05f;
    const auto decoded = DecodeLdpc174(noise, 20);
    CHECK(!decoded.has_value());
}
