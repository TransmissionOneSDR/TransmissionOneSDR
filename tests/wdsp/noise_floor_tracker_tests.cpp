#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

#include "hl2/wdsp/noise_floor_tracker.hpp"

using namespace hl2::wdsp;

// These tests are the specification of the noise-floor tracker (see noise_floor_tracker.hpp), including exact
// single-step values worked out by hand.

namespace {
std::vector<float> Flat(size_t count, float db) { return std::vector<float>(count, db); }
} // namespace

TEST_CASE("NoiseFloorTracker starts at -200 dB and ignores an empty frame", "[wdsp]") {
    NoiseFloorState state;
    REQUIRE(state.quietPowerDb == -200.0);
    REQUIRE(state.smoothedDb == -200.0);
    UpdateNoiseFloor(state, {}, NoiseFloorParams{});
    REQUIRE(state.quietPowerDb == -200.0);
    REQUIRE(state.smoothedDb == -200.0);
}

TEST_CASE("NoiseFloorTracker creeps up 1 dB per frame when no bins are quiet, 3 dB during fast attack", "[wdsp]") {
    // Bins at -100 dB, estimate at -200 dB: nothing is below the estimate, so it is too low and creeps up.
    const auto bins = Flat(100, -100.0f);
    NoiseFloorState slow;
    NoiseFloorParams params;
    params.requiredFraction = 0.5;
    UpdateNoiseFloor(slow, bins, params);
    REQUIRE(slow.quietPowerDb == Catch::Approx(-199.0).margin(1e-9));

    NoiseFloorState fast;
    params.fastAttack = true;
    UpdateNoiseFloor(fast, bins, params);
    REQUIRE(fast.quietPowerDb == Catch::Approx(-197.0).margin(1e-9));
}

TEST_CASE("NoiseFloorTracker moves halfway, in linear power, toward the quiet bins' mean", "[wdsp]") {
    // Estimate at -90 dB, every bin at -100 dB (all quiet): mean power 1e-10, old estimate power 1e-9, so the new
    // estimate is the power midpoint 5.5e-10 = -92.596... dB.
    NoiseFloorState state;
    state.quietPowerDb = -90.0;
    state.smoothedDb = -90.0;
    NoiseFloorParams params;
    params.requiredFraction = 0.5;
    UpdateNoiseFloor(state, Flat(64, -100.0f), params);
    REQUIRE(state.quietPowerDb == Catch::Approx(10.0 * std::log10(5.5e-10)).margin(1e-6));
}

TEST_CASE("NoiseFloorTracker needs at least the required fraction of bins to be quiet", "[wdsp]") {
    // 10 bins, 30% required = 3. Two bins are quiet (below the -90 estimate): not enough, so it creeps instead.
    std::vector<float> bins(10, -50.0f);
    bins[0] = -100.0f;
    bins[1] = -100.0f;
    NoiseFloorState state;
    state.quietPowerDb = -90.0;
    NoiseFloorParams params;
    params.requiredFraction = 0.3;
    UpdateNoiseFloor(state, bins, params);
    REQUIRE(state.quietPowerDb == Catch::Approx(-89.0).margin(1e-9)); // -90 + 1
}

TEST_CASE("NoiseFloorTracker's estimate is not dragged up by a few loud bins", "[wdsp]") {
    // Mostly -100 dB noise with two very strong signals: the loud bins are above the estimate so they never count.
    std::vector<float> bins(100, -100.0f);
    bins[10] = -20.0f;
    bins[70] = -10.0f;
    NoiseFloorState state;
    NoiseFloorParams params;
    params.requiredFraction = 0.5;
    params.fastAttack = true;
    params.elapsedMs = 16.0;
    for (int i = 0; i < 400; i++) UpdateNoiseFloor(state, bins, params);
    REQUIRE(state.quietPowerDb < -95.0);
    REQUIRE(state.quietPowerDb > -105.0);
}

TEST_CASE("NoiseFloorTracker converges onto a flat noise floor", "[wdsp]") {
    const auto bins = Flat(200, -120.0f);
    NoiseFloorState state;
    NoiseFloorParams params;
    params.requiredFraction = 0.15;
    params.elapsedMs = 16.0;
    params.attackMs = 200.0;
    for (int i = 0; i < 600; i++) UpdateNoiseFloor(state, bins, params);
    REQUIRE(state.quietPowerDb == Catch::Approx(-120.0).margin(3.5)); // settles just above the bins so they still qualify
    REQUIRE(state.smoothedDb == Catch::Approx(state.quietPowerDb).margin(0.5));
}

TEST_CASE("NoiseFloorTracker smooths by elapsed time over the attack time", "[wdsp]") {
    NoiseFloorState state; // estimate -200; bins at -100 make it creep to -199 this frame
    state.smoothedDb = -200.0;
    NoiseFloorParams params;
    params.requiredFraction = 0.5;
    params.attackMs = 1000.0;
    params.elapsedMs = 500.0; // half the attack time has passed, so cover half the distance
    UpdateNoiseFloor(state, Flat(50, -100.0f), params);
    // quiet estimate is -199, smoothed starts at -200: -200 + (-199 - -200) * 0.5 = -199.5
    REQUIRE(state.smoothedDb == Catch::Approx(-199.5).margin(1e-9));
}

TEST_CASE("NoiseFloorTracker's smoothing never overshoots and fast attack snaps at once", "[wdsp]") {
    NoiseFloorParams params;
    params.requiredFraction = 0.5;
    params.attackMs = 100.0;
    params.elapsedMs = 5000.0; // far longer than the attack time: share is capped at 1
    NoiseFloorState capped;
    UpdateNoiseFloor(capped, Flat(50, -100.0f), params);
    REQUIRE(capped.smoothedDb == Catch::Approx(capped.quietPowerDb).margin(1e-9));

    NoiseFloorParams fast;
    fast.requiredFraction = 0.5;
    fast.fastAttack = true;
    fast.elapsedMs = 0.0; // no elapsed time at all, but fast attack still snaps
    NoiseFloorState snapped;
    UpdateNoiseFloor(snapped, Flat(50, -100.0f), fast);
    REQUIRE(snapped.smoothedDb == Catch::Approx(snapped.quietPowerDb).margin(1e-9));

    NoiseFloorParams zeroElapsed;
    zeroElapsed.requiredFraction = 0.5;
    zeroElapsed.elapsedMs = 0.0;
    NoiseFloorState none;
    UpdateNoiseFloor(none, Flat(50, -100.0f), zeroElapsed);
    REQUIRE(none.smoothedDb == -200.0); // no time passed and no fast attack: no movement
}

TEST_CASE("NoiseFloorTracker keeps both values within +/-200 dB", "[wdsp]") {
    NoiseFloorState state;
    state.quietPowerDb = 199.5;
    NoiseFloorParams params;
    params.requiredFraction = 1.0;
    params.fastAttack = true;
    UpdateNoiseFloor(state, Flat(8, 500.0f), params); // no bin is below 199.5, so it creeps by 3 - then is clamped
    REQUIRE(state.quietPowerDb == 200.0);
}
