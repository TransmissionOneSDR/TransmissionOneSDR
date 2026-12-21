#include <algorithm>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "trace_smoothing.hpp"

using namespace hl2::gui;
using Catch::Approx;

namespace {
float Spread(const std::vector<float>& v) {
    const auto [lo, hi] = std::minmax_element(v.begin(), v.end());
    return *hi - *lo;
}
}  // namespace

TEST_CASE("Off leaves the trace as it is, and each step smooths more", "[smoothing]") {
    std::vector<float> jagged(2000);
    for (std::size_t i = 0; i < jagged.size(); ++i) jagged[i] = i % 2 ? -60.0f : -80.0f;

    auto off = jagged;
    SmoothTraceAcross(off, TraceSmoothingFor(0).acrossDivisor);
    CHECK(off == jagged);

    float last = Spread(jagged);
    double lastSeconds = 0.0;
    for (int level = 1; level <= 3; ++level) {
        auto v = jagged;
        SmoothTraceAcross(v, TraceSmoothingFor(level).acrossDivisor);
        CHECK(v.size() == jagged.size());
        CHECK(Spread(v) < last);
        last = Spread(v);
        CHECK(TraceSmoothingFor(level).averageSeconds > lastSeconds);
        lastSeconds = TraceSmoothingFor(level).averageSeconds;
    }
}

TEST_CASE("A flat trace stays flat, and odd sizes are safe", "[smoothing]") {
    std::vector<float> flat(500, -70.0f);
    SmoothTraceAcross(flat, TraceSmoothingFor(3).acrossDivisor);
    CHECK(flat.front() == Approx(-70.0f));
    CHECK(flat.back() == Approx(-70.0f));

    std::vector<float> none, two{-1.0f, -9.0f};
    SmoothTraceAcross(none, 200);
    SmoothTraceAcross(two, 200);
    CHECK(none.empty());
    CHECK(two == std::vector<float>{-1.0f, -9.0f});
    CHECK(TraceSmoothingFor(-4).acrossDivisor == TraceSmoothingFor(0).acrossDivisor);
    CHECK(TraceSmoothingFor(99).acrossDivisor == TraceSmoothingFor(3).acrossDivisor);
}
