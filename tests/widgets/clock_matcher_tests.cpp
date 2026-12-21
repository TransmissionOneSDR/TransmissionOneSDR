// Clock matching (2026-11-29), with two simulated clocks: half an hour of audio at a few hundred parts per million apart.
#include <algorithm>
#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "hl2/audio/clock_matcher.hpp"

using hl2::audio::ClockMatcher;

namespace {
struct Run {
    double lowest = 1e12, highest = 0.0, leastStep = 2.0, mostStep = 0.0;
    int gaps = 0, drops = 0;
};

// The source delivers 512-frame blocks on its clock; the device takes 480 frames every 10 ms on its own.
Run Simulate(double sourceFaster, double minutes) {
    ClockMatcher matcher(48000.0, 0.08);
    Run run;
    double waiting = 0.0, owed = 0.0, position = 0.0;
    bool started = false;
    const int pulls = static_cast<int>(minutes * 60.0 * 100.0);
    for (int i = 0; i < pulls; ++i) {
        owed += 480.0 * (1.0 + sourceFaster);
        while (owed >= 512.0) { owed -= 512.0; waiting += 512.0; }
        const auto plan = matcher.Next(static_cast<std::size_t>(waiting), 480);
        if (plan.hold) { if (started) ++run.gaps; continue; }
        started = true;
        if (plan.drop > 0) { ++run.drops; waiting -= static_cast<double>(plan.drop); }
        position += 480.0 * plan.step;
        const double used = std::floor(position);
        position -= used;
        if (waiting < used) { ++run.gaps; waiting = 0.0; } else { waiting -= used; }
        if (i > 3000) {   // after the first half minute
            run.lowest = std::min(run.lowest, waiting);
            run.highest = std::max(run.highest, waiting);
        }
        run.leastStep = std::min(run.leastStep, plan.step);
        run.mostStep = std::max(run.mostStep, plan.step);
    }
    return run;
}
}  // namespace

TEST_CASE("Clock matching holds the waiting audio steady, with no gaps or drops, for clocks up to 400 ppm apart", "[clockmatch]") {
    for (const double ppm : {-400.0, -200.0, -20.0, 0.0, 20.0, 200.0, 400.0}) {
        const Run run = Simulate(ppm * 1e-6, 30.0);
        INFO(ppm << " ppm: waiting " << run.lowest << " to " << run.highest << ", gaps " << run.gaps << ", drops " << run.drops << ", step "
                 << run.leastStep << " to " << run.mostStep);
        CHECK(run.gaps == 0);
        CHECK(run.drops == 0);
        CHECK(run.lowest > 480.0 + 2.0);          // always enough for the next pull
        CHECK(run.highest < 48000.0 * 0.16);      // never creeps towards a long delay
        CHECK(run.leastStep >= 1.0 - ClockMatcher::kMostChange - 1e-12);
        CHECK(run.mostStep <= 1.0 + ClockMatcher::kMostChange + 1e-12);
    }
}

TEST_CASE("Clock matching builds its cushion first, rebuilds it after running out, and drops a pile-up at once", "[clockmatch]") {
    ClockMatcher matcher(48000.0, 0.08);   // 3840 frames
    CHECK(matcher.Next(1000, 480).hold);
    CHECK_FALSE(matcher.Next(4000, 480).hold);
    CHECK_FALSE(matcher.Next(100, 480).hold);   // ran out: what is left plays
    CHECK(matcher.Next(600, 480).hold);         // and the cushion is built again
    CHECK_FALSE(matcher.Next(3900, 480).hold);
    const auto piled = matcher.Next(48000, 480);
    CHECK(piled.drop == 48000 - 3840);
    CHECK(std::abs(piled.step - 1.0) < 1e-6);
}
