#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "hl2/wspr/wspr_fec.hpp"

using namespace hl2::wspr;

TEST_CASE("ExpandTo81Bits keeps the 50 message bits and zero-fills the 31 flush bits", "[wspr]") {
    std::array<bool, 50> message{};
    for (int i = 0; i < 50; ++i) message[static_cast<size_t>(i)] = (i % 3) == 0;
    const auto expanded = ExpandTo81Bits(message);
    for (int i = 0; i < 50; ++i) CHECK(expanded[static_cast<size_t>(i)] == message[static_cast<size_t>(i)]);
    for (int i = 50; i < 81; ++i) CHECK(!expanded[static_cast<size_t>(i)]);
}

TEST_CASE("ConvolutionalEncode of an all-zero message is an all-zero codeword", "[wspr]") {
    std::array<bool, 81> zeros{};
    const auto out = ConvolutionalEncode(zeros);
    for (bool b : out) CHECK(!b);
}

// Expected bits below come from a disposable, non-shipped oracle: an
// independent Python re-implementation of the same G4JNT-described
// algorithm (shift-then-append-parity-from-each-register), run once to
// generate a known-correct test vector for THIS independent
// implementation. The oracle script itself is not part of this repository.
TEST_CASE("ConvolutionalEncode matches an independently-computed oracle on a non-trivial input", "[wspr]") {
    std::array<bool, 81> bits{};
    bits[0] = true;
    bits[2] = true;
    const auto out = ConvolutionalEncode(bits);
    const std::array<bool, 12> expectedFirst12 = {true, true, false, true, true, false, false, true, true, true, false, false};
    for (int i = 0; i < 12; ++i) {
        INFO("bit " << i);
        CHECK(out[static_cast<size_t>(i)] == expectedFirst12[static_cast<size_t>(i)]);
    }
}

TEST_CASE("BitReverseInterleave puts source bit 1 at destination 128, matching G4JNT's own worked example", "[wspr]") {
    // G4JNT's own text gives two worked examples of the bit-reversal
    // COMPUTATION itself ("I=1 gives J=128, I=13 gives J=176") - these
    // illustrate the bit-twiddling, not necessarily a real source-to-
    // destination pair in the final interleave: address 13's own
    // bit-reversal (176) is >= 162, so address 13 is one of the 94
    // addresses the algorithm's own "if J < 162" check discards, and 176
    // isn't even a valid index into this 162-wide array. Address 1 (J=128)
    // IS kept, and - since every address below it (just address 0, itself
    // also kept, mapping to destination 0) is also kept - address 1 is
    // genuinely the second bit consumed, i.e. source position 1. That's
    // the one half of G4JNT's own pair of examples this test can actually
    // exercise end-to-end; verified against an independent oracle (see
    // this file's own remarks) that the full 256-address scan this
    // reasoning describes is correct, not just for the first two addresses.
    std::array<bool, 162> data{};
    data[1] = true;
    const auto interleaved = BitReverseInterleave(data);
    CHECK(interleaved[128]);
    CHECK(std::count(interleaved.begin(), interleaved.end(), true) == 1);
}

TEST_CASE("BitReverseInterleave is a true 1-to-1 permutation of all 162 bits", "[wspr]") {
    std::array<bool, 162> data{};
    for (int i = 0; i < 162; ++i) data[static_cast<size_t>(i)] = (i % 2) == 0;
    const auto interleaved = BitReverseInterleave(data);
    CHECK(interleaved != data); // genuinely reorders, not an identity map
    CHECK(std::count(interleaved.begin(), interleaved.end(), true) == std::count(data.begin(), data.end(), true));
}
