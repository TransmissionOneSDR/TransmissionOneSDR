#include "cross_needle_math.hpp"
#include <limits>

#include <catch2/catch_test_macros.hpp>

using namespace hl2::gui;

TEST_CASE("Cross-needle meter: reflected power follows the SWR", "[meter]") {
    CHECK(ReflectedFromSwr(100.0, 1.0) == 0.0);
    CHECK(std::abs(ReflectedFromSwr(100.0, 3.0) - 25.0) < 1e-9);
    CHECK(ReflectedFromSwr(100.0, 0.0) == 0.0);
    CHECK(ReflectedFromSwr(100.0, std::numeric_limits<double>::infinity()) == 100.0);
}

TEST_CASE("Cross-needle meter: ranges and needle travel", "[meter]") {
    CHECK(CrossNeedleRangeFor(5.0) == 20.0);
    CHECK(CrossNeedleRangeFor(100.0) == 200.0);
    CHECK(CrossNeedleRangeFor(1500.0) == 2000.0);
    CHECK(CrossNeedleDeflection(5.0, 20.0) == 0.5);
    CHECK(CrossNeedleDeflection(50.0, 20.0) == 1.0);
}
