#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "hl2/audio/rx_assist.hpp"

using hl2::audio::AutoNrDecider;
using hl2::audio::AutoSquelchLevel;
using hl2::audio::WhistleTracker;

namespace {
WhistleTracker::Changes Hear(WhistleTracker& tracker, std::vector<double> hz) { return tracker.Update(hz); }
} // namespace

TEST_CASE("Whistle hunter notches a whistle heard twice and lets it go when it is missed twice") {
    WhistleTracker tracker;
    CHECK(Hear(tracker, {14201000.0}).add.empty());
    const auto notched = Hear(tracker, {14201020.0});
    REQUIRE(notched.add.size() == 1);
    CHECK(notched.add[0] == 14201020.0);
    CHECK(Hear(tracker, {14201030.0}).add.empty());
    CHECK(Hear(tracker, {}).remove.empty());
    CHECK(Hear(tracker, {14201020.0}).remove.empty());
    CHECK(Hear(tracker, {}).remove.empty());
    const auto gone = Hear(tracker, {});
    REQUIRE(gone.remove.size() == 1);
    CHECK(gone.remove[0] == 14201020.0);
}

TEST_CASE("Whistle hunter wants two sightings running, notches four at most, and obeys the operator") {
    WhistleTracker tracker;
    CHECK(Hear(tracker, {1000.0}).add.empty());
    CHECK(Hear(tracker, {}).add.empty());
    CHECK(Hear(tracker, {1000.0}).add.empty());

    tracker.Reset();
    const std::vector<double> six{1000.0, 1300.0, 1600.0, 1900.0, 2200.0, 2500.0};
    CHECK(Hear(tracker, six).add.empty());
    CHECK(Hear(tracker, six).add == std::vector<double>{1000.0, 1300.0, 1600.0, 1900.0});

    tracker.Suppress(1000.0);
    const auto after = Hear(tracker, six);
    CHECK(after.remove.empty());
    CHECK(after.add == std::vector<double>{2200.0}); // its place goes to the next one; the suppressed one stays out
    CHECK(Hear(tracker, six).add.empty());
}

TEST_CASE("Auto level keeps the squelch a margin above the noise and ignores small changes") {
    AutoSquelchLevel level;
    CHECK_FALSE(level.Has());
    CHECK(level.Update(-100.0));
    CHECK(level.ThresholdDb() == -100.0 + AutoSquelchLevel::kMarginDb);
    CHECK_FALSE(level.Update(-99.0));
    CHECK(level.Update(-97.0));
    CHECK(level.ThresholdDb() == -91.0);
    level.Reset();
    CHECK(level.Update(-97.5));
}

TEST_CASE("Auto NR decides at once, then changes only when two measurements agree") {
    AutoNrDecider nr;
    CHECK(nr.Update(8.0));
    CHECK(nr.On());
    CHECK_FALSE(nr.Update(30.0));
    CHECK_FALSE(nr.Update(19.0)); // between the limits: no change, and the run is broken
    CHECK_FALSE(nr.Update(30.0));
    CHECK(nr.Update(30.0));
    CHECK_FALSE(nr.On());
    CHECK_FALSE(nr.Update(17.0));
    CHECK_FALSE(nr.Update(10.0));
    CHECK(nr.Update(10.0));
    CHECK(nr.On());
    nr.Restart(); // a new station: decided at once, the old answer held until then
    CHECK(nr.On());
    CHECK(nr.Update(40.0));
    CHECK_FALSE(nr.On());
    nr.Restart();
    CHECK_FALSE(nr.Update(35.0));
    nr.Reset();
    CHECK_FALSE(nr.Known());
    CHECK(nr.Update(40.0));
    CHECK_FALSE(nr.On());
}

TEST_CASE("Auto NR picks the neural noise reduction for very weak stations only when it is allowed") {
    AutoNrDecider nr;
    CHECK(nr.Update(5.0));   // not allowed: NR2 however weak
    CHECK(nr.Kind() == hl2::audio::AutoNrKind::Nr2);
    nr.Reset();
    nr.SetNeuralAllowed(true);
    CHECK(nr.Update(5.0));
    CHECK(nr.Kind() == hl2::audio::AutoNrKind::Neural);
    CHECK_FALSE(nr.Update(10.0)); // between 8 and 12: stays neural
    CHECK_FALSE(nr.Update(10.0));
    CHECK_FALSE(nr.Update(14.0)); // above 12: wants NR2, once
    CHECK(nr.Update(14.0));       // twice: changes
    CHECK(nr.Kind() == hl2::audio::AutoNrKind::Nr2);
    CHECK_FALSE(nr.Update(10.0)); // between 8 and 15: stays NR2
    CHECK_FALSE(nr.Update(6.0));
    CHECK(nr.Update(6.0));        // below 8 twice: neural again
    CHECK(nr.Kind() == hl2::audio::AutoNrKind::Neural);
    CHECK_FALSE(nr.Update(30.0)); // a strong station goes straight to none, after two
    CHECK(nr.Update(30.0));
    CHECK_FALSE(nr.On());
    CHECK_FALSE(nr.Update(5.0));  // two different wishes in a row do not add up
    CHECK_FALSE(nr.Update(12.0));
    CHECK_FALSE(nr.On());
}

TEST_CASE("Auto NR turns a neural choice into NR2 at once when neural is no longer allowed") {
    AutoNrDecider nr;
    nr.SetNeuralAllowed(true);
    CHECK(nr.Update(3.0));
    CHECK(nr.Kind() == hl2::audio::AutoNrKind::Neural);
    nr.SetNeuralAllowed(false);
    CHECK(nr.Kind() == hl2::audio::AutoNrKind::Nr2);
    CHECK(nr.On());
}

TEST_CASE("Auto NR scales the neural strength with the signal, within 0.8 and 1.4 times the operator's own") {
    AutoNrDecider nr;
    CHECK(nr.NeuralStrengthFactor() == 1.0);   // nothing measured yet
    nr.SetNeuralAllowed(true);
    nr.Update(8.0);
    CHECK(nr.NeuralStrengthFactor() == Catch::Approx(1.0));
    nr.Update(0.0);
    CHECK(nr.NeuralStrengthFactor() == Catch::Approx(1.4));
    nr.Update(-20.0);
    CHECK(nr.NeuralStrengthFactor() == Catch::Approx(1.4));   // capped
    nr.Update(12.0);
    CHECK(nr.NeuralStrengthFactor() == Catch::Approx(0.8));
    nr.Update(40.0);
    CHECK(nr.NeuralStrengthFactor() == Catch::Approx(0.8));   // floored
}

TEST_CASE("Auto NR keeps new limits in order and uses them") {
    AutoNrDecider nr;
    nr.SetLimits(25.0, 30.0, 10.0, 15.0);
    CHECK(nr.Update(24.0));   // below the new NR2 limit
    CHECK(nr.On());
    nr.Reset();
    nr.SetLimits(5.0, 3.0, 20.0, 1.0);   // out of order: pushed back into order
    nr.SetNeuralAllowed(true);
    CHECK(nr.Update(0.0));
    CHECK(nr.Kind() == hl2::audio::AutoNrKind::Neural);   // 0 dB is below the neural limit of 20
    CHECK_FALSE(nr.Update(21.0));                         // neural off limit is at least 21, so this is still neural
    CHECK_FALSE(nr.Update(21.0));
    CHECK(nr.Kind() == hl2::audio::AutoNrKind::Neural);
}
