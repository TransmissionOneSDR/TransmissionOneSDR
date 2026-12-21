#include "system_monitor_math.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace hl2::gui;

TEST_CASE("CPU monitor works out this program's and the whole PC's share", "[monitor]") {
    const CpuPercent p = CpuBetween({100, 1000, 2000}, {200, 1600, 3000});
    CHECK(p.app == 10.0);
    CHECK(p.whole == 40.0);
    CHECK(CpuBetween({0, 0, 500}, {0, 0, 500}).whole == 0.0);   // no time passed
}

TEST_CASE("Network monitor rates never go negative", "[monitor]") {
    CHECK(RatePerSecond(1000, 3000, 2.0) == 1000.0);
    CHECK(RatePerSecond(3000, 10, 1.0) == 0.0);   // the counter started again
    CHECK(RatePerSecond(0, 10, 0.0) == 0.0);
}
