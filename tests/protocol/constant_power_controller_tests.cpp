#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <cmath>

#include "hl2/protocol/constant_power_controller.hpp"

using hl2::protocol::ConstantPowerController;
using hl2::protocol::ConstantPowerDrive;

namespace {

// A simulated power amplifier: amplitude ~ (level + 1) * mag, power ~ amplitude^2, scaled so full drive gives `fullWatts`.
// `gainError` skews the model the controller assumes, to prove the loop still converges when reality differs.
double SimulatedWatts(const ConstantPowerDrive& d, double fullWatts, double gainError = 1.0) {
    const double amp = (d.level + 1) * d.mag * gainError;
    return fullWatts * (amp * amp) / (16.0 * 16.0);
}

// Runs the loop the way the app does: measure, update, until converged or out of iterations. Returns iterations used.
int Run(ConstantPowerController& c, double fullWatts, double gainError = 1.0, int maxIterations = 12) {
    for (int i = 0; i < maxIterations; i++) {
        c.Update(SimulatedWatts(c.Current(), fullWatts, gainError));
        if (c.Converged()) return i + 1;
    }
    return maxIterations;
}

} // namespace

TEST_CASE("ConstantPowerController: converges to 5 W within tolerance from a cold start", "[protocol]") {
    ConstantPowerController c(5.0);
    c.Seed(ConstantPowerController::ConservativeStart());
    const int iterations = Run(c, /*fullWatts=*/6.0);
    REQUIRE(c.Converged());
    CHECK(iterations <= 8);
    CHECK(std::abs(SimulatedWatts(c.Current(), 6.0) - 5.0) / 5.0 <= 0.03);
    CHECK(c.Current().level <= 15);
    CHECK(c.Current().mag <= 1.0);
}

TEST_CASE("ConstantPowerController: reaches other targets and starts from a previous setting", "[protocol]") {
    for (double target : {0.5, 1.0, 2.5, 4.0}) {
        ConstantPowerController c(target);
        c.Seed(ConstantPowerController::ConservativeStart());
        Run(c, 6.0);
        INFO("target " << target);
        REQUIRE(c.Converged());
        CHECK(std::abs(SimulatedWatts(c.Current(), 6.0) - target) / target <= 0.03);
    }
    // The next sweep step starts from the last converged drive, on a slightly different band gain: it needs few iterations.
    ConstantPowerController c(5.0);
    c.Seed(ConstantPowerController::ConservativeStart());
    Run(c, 6.0);
    const ConstantPowerDrive converged = c.Current();
    c.Seed(converged);
    const int iterations = Run(c, 5.7); // the PA is a little weaker at the next frequency
    REQUIRE(c.Converged());
    CHECK(iterations <= 4);
}

TEST_CASE("ConstantPowerController: converges even when the real PA differs from the model", "[protocol]") {
    for (double gainError : {0.95, 1.2, 1.6, 2.0}) { // all leave 5 W reachable (6 W * gain^2 >= 5)
        ConstantPowerController c(5.0);
        c.Seed(ConstantPowerController::ConservativeStart());
        Run(c, 6.0, gainError, 14);
        INFO("gain error " << gainError);
        REQUIRE(c.Converged());
        CHECK(std::abs(SimulatedWatts(c.Current(), 6.0, gainError) - 5.0) / 5.0 <= 0.03);
    }
}

TEST_CASE("ConstantPowerController: reports when the radio cannot reach the target and never exceeds full drive", "[protocol]") {
    ConstantPowerController c(5.0);
    c.Seed(ConstantPowerController::ConservativeStart());
    Run(c, /*fullWatts=*/3.5, 1.0, 14); // this band only makes 3.5 W at full drive
    CHECK_FALSE(c.Converged());
    CHECK(c.AtLimit());
    CHECK(c.Current().level == ConstantPowerController::kMaxLevel);
    CHECK(c.Current().mag == Catch::Approx(ConstantPowerController::kMaxMag));
}

TEST_CASE("ConstantPowerController: no power reading pushes up by a bounded step, never past full drive", "[protocol]") {
    ConstantPowerController c(5.0);
    c.Seed({0, 0.05});
    for (int i = 0; i < 40; i++) {
        c.Update(0.0); // the radio is not putting anything out
        CHECK(c.Current().level >= 0);
        CHECK(c.Current().level <= ConstantPowerController::kMaxLevel);
        CHECK(c.Current().mag <= ConstantPowerController::kMaxMag);
        CHECK(c.Current().mag >= ConstantPowerController::kMinMag);
    }
    CHECK(c.Current().level == ConstantPowerController::kMaxLevel); // it eventually reaches the limit, and stops there
}

TEST_CASE("ConstantPowerController: too much power backs the drive off", "[protocol]") {
    ConstantPowerController c(5.0);
    c.Seed({15, 1.0});
    const ConstantPowerDrive before = c.Current();
    c.Update(20.0); // 4x the target
    const double beforeAmp = (before.level + 1) * before.mag;
    const double afterAmp = (c.Current().level + 1) * c.Current().mag;
    CHECK(afterAmp < beforeAmp);
    // A single step is bounded: it never cuts the amplitude by more than the minimum step factor.
    CHECK(afterAmp >= beforeAmp * ConstantPowerController::kMinStepFactor - 1e-9);
}

TEST_CASE("ConstantPowerController: garbage readings are treated as no power, not a crash", "[protocol]") {
    ConstantPowerController c(5.0);
    c.Seed(ConstantPowerController::ConservativeStart());
    CHECK_NOTHROW(c.Update(std::nan("")));
    CHECK_NOTHROW(c.Update(-3.0));
    CHECK_NOTHROW(c.Update(1e12));
    CHECK(c.Current().level >= 0);
    CHECK(c.Current().level <= 15);
    CHECK(c.Current().mag >= ConstantPowerController::kMinMag);
    CHECK(c.Current().mag <= ConstantPowerController::kMaxMag);
}

TEST_CASE("ConstantPowerController: a converged controller holds its drive", "[protocol]") {
    ConstantPowerController c(5.0);
    c.Seed(ConstantPowerController::ConservativeStart());
    Run(c, 6.0);
    REQUIRE(c.Converged());
    const ConstantPowerDrive held = c.Current();
    c.Update(SimulatedWatts(held, 6.0));
    CHECK(c.Current().level == held.level);
    CHECK(c.Current().mag == Catch::Approx(held.mag));
}
