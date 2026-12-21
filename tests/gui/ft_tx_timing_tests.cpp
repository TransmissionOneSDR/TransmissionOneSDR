#include <catch2/catch_test_macros.hpp>

#include "../../app/hl2_gui/ft_tx_timing.hpp"

using namespace hl2::gui;

TEST_CASE("FT auto TX waits for the decodes, but never past its latest start", "[ft8][gui]") {
    CHECK(DecideFtTxStart(0, true, kFt8TxLatestStartMs) == FtTxStart::Send);
    CHECK(DecideFtTxStart(0, false, kFt8TxLatestStartMs) == FtTxStart::Wait);
    CHECK(DecideFtTxStart(1500, false, kFt8TxLatestStartMs) == FtTxStart::Wait);
    CHECK(DecideFtTxStart(1600, false, kFt8TxLatestStartMs) == FtTxStart::Send);   // no more waiting
    CHECK(DecideFtTxStart(1800, true, kFt8TxLatestStartMs) == FtTxStart::Send);
    CHECK(DecideFtTxStart(1801, true, kFt8TxLatestStartMs) == FtTxStart::TooLate);
    CHECK(DecideFtTxStart(901, false, kFt4TxLatestStartMs) == FtTxStart::Send);
    CHECK(DecideFtTxStart(1200, false, kFt4TxLatestStartMs) == FtTxStart::TooLate);
}

TEST_CASE("FT auto TX audio keeps its place in the slot", "[ft8][gui]") {
    const std::vector<float> message(48000, 1.0f);   // one second
    // Keyed at once: half a second of silence, then the whole message.
    const auto early = AlignFtTxAudio(message, 0, 48000);
    REQUIRE(early.size() == 48000 + 24000);
    CHECK(early[23999] == 0.0f);
    CHECK(early[24000] == 1.0f);
    // Keyed exactly on time: untouched.
    CHECK(AlignFtTxAudio(message, 500, 48000) == message);
    // Keyed 0.6 s late: those 0.6 s are left off, so what is sent ends when it always would, and starts without a click.
    const auto late = AlignFtTxAudio(message, 1100, 48000);
    REQUIRE(late.size() == 48000 - 28800);
    CHECK(late.front() == 0.0f);
    CHECK(late[1000] == 1.0f);
    CHECK(AlignFtTxAudio(message, 5000, 48000).empty());
}
