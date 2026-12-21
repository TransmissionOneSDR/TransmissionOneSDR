#include <catch2/catch_test_macros.hpp>

#include "hl2/protocol/tx_iq_frame.hpp"

using namespace hl2::protocol;

TEST_CASE("TxIqFrame::Pack produces 8 bytes per sample slot", "[protocol][tx]") {
    std::vector<float> i = {0.0f, 0.5f};
    std::vector<float> q = {0.0f, -0.5f};
    auto packed = TxIqFrame::Pack(i, q);
    REQUIRE(packed.size() == 16);
}

TEST_CASE("TxIqFrame::Pack leaves the sidetone slot (first 4 bytes) zero", "[protocol][tx]") {
    std::vector<float> i = {0.9f};
    std::vector<float> q = {-0.9f};
    auto packed = TxIqFrame::Pack(i, q);
    REQUIRE(packed[0] == 0);
    REQUIRE(packed[1] == 0);
    REQUIRE(packed[2] == 0);
    REQUIRE(packed[3] == 0);
}

TEST_CASE("TxIqFrame::Pack encodes I/Q as big-endian int16 with LSB masked", "[protocol][tx]") {
    // 1.0 clamped -> 32767 = 0x7FFF, but the low byte's bit 0 gets masked -> 0x7FFE.
    std::vector<float> i = {1.0f};
    std::vector<float> q = {-1.0f};
    auto packed = TxIqFrame::Pack(i, q);
    REQUIRE(packed[4] == 0x7F);
    REQUIRE(packed[5] == 0xFE); // 0xFF & 0xFE
    // -1.0 * 32767 = -32767 = 0x8001 (two's complement 16-bit)
    REQUIRE(packed[6] == 0x80);
    REQUIRE(packed[7] == 0x00); // 0x01 & 0xFE
}

TEST_CASE("TxIqFrame::Pack clamps out-of-range values instead of wrapping", "[protocol][tx]") {
    std::vector<float> i = {5.0f}; // way out of [-1, 1]
    std::vector<float> q = {-5.0f};
    auto packed = TxIqFrame::Pack(i, q);
    // Clamped to 1.0 -> same as the exact-1.0 case above.
    REQUIRE(packed[4] == 0x7F);
    REQUIRE(packed[5] == 0xFE);
}

TEST_CASE("TxIqFrame::Pack rejects mismatched I/Q lengths", "[protocol][tx]") {
    std::vector<float> i = {0.1f, 0.2f};
    std::vector<float> q = {0.1f};
    REQUIRE_THROWS_AS(TxIqFrame::Pack(i, q), std::invalid_argument);
}

// Added 2026-09-25 with the rewrite of TxIqFrame as this project's own implementation: the wire layout is pinned
// down by exact expected bytes, including rounding, sign handling and NaN safety.
TEST_CASE("TxIqFrame::Pack writes mid-scale and negative values as exact big-endian words", "[protocol][tx]") {
    // 0.5 * 32767 = 16383.5, rounds to 16384 = 0x4000 (bit 0 already clear).
    // -0.5 * 32767 = -16383.5, rounds away from zero to -16384 = 0xC000.
    // 0.25 * 32767 = 8191.75 -> 8192 = 0x2000; -0.25 -> -8192 = 0xE000.
    std::vector<float> i = {0.5f, -0.25f};
    std::vector<float> q = {-0.5f, 0.25f};
    auto packed = TxIqFrame::Pack(i, q);
    REQUIRE(packed.size() == 16);
    // record 0: I = 0x4000, Q = 0xC000
    REQUIRE(packed[4] == 0x40);
    REQUIRE(packed[5] == 0x00);
    REQUIRE(packed[6] == 0xC0);
    REQUIRE(packed[7] == 0x00);
    // record 1 starts at byte 8: I = 0xE000, Q = 0x2000
    REQUIRE(packed[12] == 0xE0);
    REQUIRE(packed[13] == 0x00);
    REQUIRE(packed[14] == 0x20);
    REQUIRE(packed[15] == 0x00);
}

TEST_CASE("TxIqFrame::Pack always clears bit 0 of each low byte", "[protocol][tx]") {
    // Sweep the whole range: no I or Q low byte may ever have bit 0 set.
    std::vector<float> i, q;
    for (int n = -1000; n <= 1000; n++) {
        i.push_back(static_cast<float>(n) / 1000.0f);
        q.push_back(static_cast<float>(-n) / 1000.0f);
    }
    auto packed = TxIqFrame::Pack(i, q);
    for (size_t slot = 0; slot < i.size(); slot++) {
        REQUIRE((packed[slot * 8 + 5] & 0x01) == 0);
        REQUIRE((packed[slot * 8 + 7] & 0x01) == 0);
    }
}

TEST_CASE("TxIqFrame::Pack sends zero, not garbage, for a NaN sample", "[protocol][tx]") {
    std::vector<float> i = {std::nanf("")};
    std::vector<float> q = {std::nanf("")};
    auto packed = TxIqFrame::Pack(i, q);
    for (size_t b = 0; b < packed.size(); b++) REQUIRE(packed[b] == 0);
}

TEST_CASE("TxIqFrame::PackInto reuses the caller's buffer and overwrites it fully", "[protocol][tx]") {
    std::vector<uint8_t> buffer(64, 0xAA); // stale contents from a previous, larger call
    std::vector<float> i = {0.0f};
    std::vector<float> q = {0.0f};
    TxIqFrame::PackInto(i, q, buffer);
    REQUIRE(buffer.size() == 8);
    for (uint8_t b : buffer) REQUIRE(b == 0);
}

TEST_CASE("TxIqFrame::Pack of an empty block is empty", "[protocol][tx]") {
    std::vector<float> none;
    REQUIRE(TxIqFrame::Pack(none, none).empty());
}
