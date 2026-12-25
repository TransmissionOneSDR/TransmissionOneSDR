#include <catch2/catch_test_macros.hpp>

#include "tx_limits.hpp"

using namespace hl2::gui;

TEST_CASE("The Hermes Lite 2 is never keyed above what it covers", "[txlimits]") {
    for (uint32_t hz : {1'850'000u, 14'200'000u, 29'600'000u, 38'400'000u}) CHECK(TxFrequencyAllowed(hz, kHl2HighestTxHz));
    for (uint32_t hz : {38'400'001u, 50'150'000u, 70'450'000u, 145'500'000u, 433'500'000u, 50'000u}) CHECK_FALSE(TxFrequencyAllowed(hz, kHl2HighestTxHz));
    CHECK(TxFrequencyAllowed(50'150'000u, kProtocol2HighestTxHz));
    CHECK_FALSE(TxFrequencyAllowed(145'500'000u, kProtocol2HighestTxHz));
}
