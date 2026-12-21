#include <catch2/catch_test_macros.hpp>

#include "hl2/protocol2/p2_alex.hpp"

using namespace hl2::protocol2;

TEST_CASE("Alex receive: boards without the filter boards are left alone", "[p2][alex]") {
    for (const uint8_t board : {uint8_t{0}, uint8_t{6}, uint8_t{254}}) {
        const auto w = ReceiveAlexWords(board, 14'200'000.0, 0.0, 1);
        CHECK(w.alex0 == 0);
        CHECK(w.alex1 == 0);
        CHECK(AlexEnableMask(board) == 0);
    }
}

TEST_CASE("Alex receive: the filter boards enabled for each ANAN", "[p2][alex]") {
    for (const int board : {1, 2, 3, 4, 20}) CHECK(AlexEnableMask(static_cast<uint8_t>(board)) == 0x01);
    for (const int board : {5, 10, 11}) CHECK(AlexEnableMask(static_cast<uint8_t>(board)) == 0x03);
}

TEST_CASE("Alex receive: band edges of the three filter sets", "[p2][alex]") {
    CHECK(AlexBandPass(1'499'999.0) == kAlexBpfBypass);
    CHECK(AlexBandPass(1'500'000.0) == kAlexBpf160);
    CHECK(AlexBandPass(3'700'000.0) == kAlexBpf80_60);
    CHECK(AlexBandPass(7'100'000.0) == kAlexBpf40_30);
    CHECK(AlexBandPass(14'200'000.0) == kAlexBpf20_15);
    CHECK(AlexBandPass(28'500'000.0) == kAlexBpf12_10);
    CHECK(AlexBandPass(50'100'000.0) == kAlexBpf6mPreamp);

    CHECK(AlexHighPass(1'000'000.0) == kAlexHpfBypass);
    CHECK(AlexHighPass(3'700'000.0) == kAlexHpf1_5MHz);
    CHECK(AlexHighPass(7'100'000.0) == kAlexHpf6_5MHz);
    CHECK(AlexHighPass(10'100'000.0) == kAlexHpf9_5MHz);
    CHECK(AlexHighPass(14'200'000.0) == kAlexHpf13MHz);
    CHECK(AlexHighPass(28'500'000.0) == kAlexHpf20MHz);
    CHECK(AlexHighPass(50'100'000.0) == kAlex6mPreamp);

    CHECK(AlexLowPass(1'900'000.0) == kAlexLpf160);
    CHECK(AlexLowPass(3'700'000.0) == kAlexLpf80);
    CHECK(AlexLowPass(7'100'000.0) == kAlexLpf60_40);
    CHECK(AlexLowPass(14'200'000.0) == kAlexLpf30_20);
    CHECK(AlexLowPass(21'200'000.0) == kAlexLpf17_15);
    CHECK(AlexLowPass(28'500'000.0) == kAlexLpf12_10);
    CHECK(AlexLowPass(50'100'000.0) == kAlexLpf6mBypass);
}

TEST_CASE("Alex receive: earlier boards pass both receivers", "[p2][alex]") {
    // 80 m and 15 m together: the high-pass follows the lower receiver, the low-pass the higher one, in either order.
    const uint32_t expected = kAlexAntenna1 | kAlexHpf1_5MHz | kAlexLpf17_15;
    CHECK(ReceiveAlexWords(3, 3'700'000.0, 21'200'000.0, 1).alex0 == expected);
    CHECK(ReceiveAlexWords(3, 21'200'000.0, 3'700'000.0, 1).alex0 == expected);
    CHECK(ReceiveAlexWords(1, 14'200'000.0, 0.0, 1).alex0 == (kAlexAntenna1 | kAlexHpf13MHz | kAlexLpf30_20));
    CHECK(ReceiveAlexWords(1, 14'200'000.0, 0.0, 1).alex1 == 0);
}

TEST_CASE("Alex receive: the one band-pass is bypassed when the two receivers need different filters", "[p2][alex]") {
    CHECK(ReceiveAlexWords(5, 14'200'000.0, 21'200'000.0, 1).alex0 == (kAlexAntenna1 | kAlexBpf20_15));
    CHECK(ReceiveAlexWords(5, 3'700'000.0, 21'200'000.0, 1).alex0 == (kAlexAntenna1 | kAlexBpfBypass));
    CHECK(ReceiveAlexWords(5, 14'200'000.0, 0.0, 1).alex1 == kAlexBpfBypass);
    CHECK(ReceiveAlexWords(20, 14'200'000.0, 0.0, 1).alex1 == 0);   // the G2E has one filter board
}

TEST_CASE("Alex receive: antenna choice, and no transmit or PureSignal relay for any input", "[p2][alex]") {
    CHECK((ReceiveAlexWords(10, 14'200'000.0, 0.0, 3).alex0 & 0x07000000u) == kAlexAntenna3);
    CHECK((ReceiveAlexWords(10, 14'200'000.0, 0.0, 9).alex0 & 0x07000000u) == kAlexAntenna1);
    for (int board = 0; board < 256; ++board) {
        for (const double hz : {0.0, 1'000'000.0, 3'700'000.0, 14'200'000.0, 30'000'000.0, 54'000'000.0}) {
            for (int antenna = 0; antenna <= 4; ++antenna) {
                const auto w = ReceiveAlexWords(static_cast<uint8_t>(board), hz, 7'100'000.0, antenna);
                REQUIRE(((w.alex0 | w.alex1) & (kAlexTransmitRelay | kAlexPureSignalRelay)) == 0);
            }
        }
    }
}
