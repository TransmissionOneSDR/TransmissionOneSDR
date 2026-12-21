#include <catch2/catch_test_macros.hpp>

#include "hl2/ft8/ft8_crc.hpp"

using namespace hl2::ft8;

namespace {
// Builds a 77-bit message with every bit 0 except the one at `setIndex`
// (or none, if setIndex is out of [0,76]).
std::array<bool, 77> MakeMessage(int setIndex = -1) {
    std::array<bool, 77> bits{};
    if (setIndex >= 0 && setIndex < 77) bits[setIndex] = true;
    return bits;
}

std::array<bool, 77> MakeMessageFromString(const char* bits) {
    std::array<bool, 77> out{};
    for (int i = 0; i < 77; ++i) out[i] = (bits[i] == '1');
    return out;
}
} // namespace

// Expected values below came from a disposable, non-shipped oracle: a
// faithful translation of the protocol's own public-domain reference
// algorithm (gen_crc14.f90, from ft4_ft8_protocols.tgz - see ft8_crc.hpp's
// own remarks), run once to generate known-correct test vectors for THIS
// independent implementation. The oracle script itself is not part of this
// repository or product.
TEST_CASE("ComputeCrc14 matches the protocol's own reference algorithm on known vectors", "[ft8]") {
    SECTION("all-zero message") {
        CHECK(ComputeCrc14(MakeMessage()) == 0x0000);
    }
    SECTION("the worked example from the reference archive's own gen_crc14.f90 usage text") {
        const auto bits = MakeMessageFromString("00000000000000000000000000100000010011011111110011011100100010100001010000001");
        CHECK(ComputeCrc14(bits) == 0x1579);
    }
    SECTION("single leading bit set") {
        CHECK(ComputeCrc14(MakeMessage(0)) == 0x2bf8);
    }
    SECTION("single trailing bit set") {
        CHECK(ComputeCrc14(MakeMessage(76)) == 0x3874);
    }
}

TEST_CASE("ComputeCrc14 is sensitive to every bit position (no silent collisions among single-bit messages)", "[ft8]") {
    // A real correctness property, not just vector-matching: flipping any
    // one bit of an all-zero message must change the CRC from 0 (the
    // all-zero message's own CRC) - if some bit position didn't, a
    // single-bit transmission error at that position would go undetected.
    for (int i = 0; i < 77; ++i) {
        INFO("bit index " << i);
        CHECK(ComputeCrc14(MakeMessage(i)) != 0x0000);
    }
}

TEST_CASE("ComputeCrc14 returns a 14-bit value", "[ft8]") {
    for (int i = -1; i < 77; ++i) {
        CHECK(ComputeCrc14(MakeMessage(i)) <= 0x3FFF);
    }
}
