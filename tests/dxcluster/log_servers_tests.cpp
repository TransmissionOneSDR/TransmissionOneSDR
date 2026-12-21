#include <catch2/catch_test_macros.hpp>

#include "hl2/dxcluster/log_servers.hpp"

using hl2::dxcluster::ShouldDropForLog;

TEST_CASE("DX cluster band change: the other log's servers are dropped, this log's stay", "[dxcluster]") {
    const std::vector<std::string> cb{"cb.example:7500", "both.example:7300"};
    const std::vector<std::string> ham{"ham.example:7300", "both.example:7300"};

    CHECK(ShouldDropForLog("ham.example:7300", "G0ABC", "26CT001", cb, ham));
    CHECK_FALSE(ShouldDropForLog("cb.example:7500", "26CT001", "26CT001", cb, ham));
    // In both lists: dropped only to log in again under the other callsign.
    CHECK(ShouldDropForLog("both.example:7300", "G0ABC", "26CT001", cb, ham));
    CHECK_FALSE(ShouldDropForLog("both.example:7300", "G0ABC", "G0ABC", cb, ham));
}

TEST_CASE("DX cluster band change: no connection keeps the wrong callsign", "[dxcluster]") {
    const std::vector<std::string> cb{"cb.example:7500"};
    const std::vector<std::string> ham{"ham.example:7300"};

    CHECK(ShouldDropForLog("cb.example:7500", "G0ABC", "26CT001", cb, ham));
    CHECK(ShouldDropForLog("removed.example:7300", "G0ABC", "26CT001", cb, ham));
    // No callsign saved for this log: nothing from the other callsign stays on.
    CHECK(ShouldDropForLog("ham.example:7300", "G0ABC", "", cb, ham));
}
