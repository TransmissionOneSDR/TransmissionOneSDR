#include <catch2/catch_test_macros.hpp>

#include "hl2/protocol/tx_frame_sender.hpp"

using namespace hl2::protocol;

TEST_CASE("TxFrameSender rejects non-multiple-of-8 pushes", "[protocol][tx]") {
    TxFrameSender sender;
    std::vector<uint8_t> bad(7, 0);
    REQUIRE_THROWS_AS(sender.Push(bad), std::invalid_argument);
}

TEST_CASE("TxFrameSender buffers bytes until a full chunk is available", "[protocol][tx]") {
    TxFrameSender sender;
    std::vector<uint8_t> half(TxFrameSender::ChunkBytes / 2, 0xAB);
    sender.Push(half);

    REQUIRE(sender.PendingCount() == TxFrameSender::ChunkBytes / 2);
    auto chunks = sender.DrainReadyChunks();
    REQUIRE(chunks.empty()); // not enough for one full chunk yet
}

TEST_CASE("TxFrameSender drains exactly one chunk once enough bytes accumulate", "[protocol][tx]") {
    TxFrameSender sender;
    std::vector<uint8_t> full(TxFrameSender::ChunkBytes, 0xCD);
    sender.Push(full);

    auto chunks = sender.DrainReadyChunks();
    REQUIRE(chunks.size() == 1);
    REQUIRE(chunks[0].size() == TxFrameSender::ChunkBytes);
    REQUIRE(sender.PendingCount() == 0);
}

TEST_CASE("TxFrameSender never drops or pads leftover bytes across calls", "[protocol][tx]") {
    TxFrameSender sender;
    // 512 samples * 8 bytes/sample = 4096 bytes, matching WDSP's own
    // typical TX buffer size - doesn't
    // divide evenly into 1008-byte chunks (4 chunks = 4032, remainder 64).
    std::vector<uint8_t> block(4096);
    for (size_t i = 0; i < block.size(); i++) block[i] = static_cast<uint8_t>(i);
    sender.Push(block);

    auto chunks = sender.DrainReadyChunks();
    REQUIRE(chunks.size() == 4);
    REQUIRE(sender.PendingCount() == 64);

    // Push another block's worth - the leftover 64 bytes must combine with
    // the new data, not be dropped.
    sender.Push(block);
    auto chunks2 = sender.DrainReadyChunks();
    REQUIRE(sender.PendingCount() == 128); // 64 + 64 leftover this time
    // Total bytes ever pushed = 8192; total bytes ever drained across both
    // rounds = (4+chunks2.size()) * 1008; the rest must still be pending.
    size_t totalDrained = (chunks.size() + chunks2.size()) * TxFrameSender::ChunkBytes;
    REQUIRE(totalDrained + sender.PendingCount() == 8192);
}

TEST_CASE("TxFrameSender::DrainOneChunk drains one at a time, leaving the rest queued", "[protocol][tx]") {
    // Added 2026-08-08 for the real jitter-buffer sender pacer - see the
    // method's own header remarks.
    TxFrameSender sender;
    std::vector<uint8_t> threeChunks(TxFrameSender::ChunkBytes * 3, 0xEF);
    sender.Push(threeChunks);

    auto first = sender.DrainOneChunk();
    REQUIRE(first.has_value());
    REQUIRE(first->size() == TxFrameSender::ChunkBytes);
    REQUIRE(sender.PendingCount() == TxFrameSender::ChunkBytes * 2); // exactly one drained, the other two still queued

    auto second = sender.DrainOneChunk();
    REQUIRE(second.has_value());
    REQUIRE(sender.PendingCount() == TxFrameSender::ChunkBytes);

    auto third = sender.DrainOneChunk();
    REQUIRE(third.has_value());
    REQUIRE(sender.PendingCount() == 0);

    auto fourth = sender.DrainOneChunk();
    REQUIRE_FALSE(fourth.has_value()); // genuinely empty now, not a stray empty vector
}
