#include <limits>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "hl2/protocol/hl2_native_swr.hpp"

using namespace hl2::protocol;
using Catch::Approx;

TEST_CASE("Hl2NativeSwrCalculator::ScaledVoltage clamps below-offset ADC counts to 0.0", "[protocol]") {
    REQUIRE(Hl2NativeSwrCalculator::ScaledVoltage(0) == Approx(0.0));
    REQUIRE(Hl2NativeSwrCalculator::ScaledVoltage(6) == Approx(0.0)); // exactly at the default offset
    REQUIRE(Hl2NativeSwrCalculator::ScaledVoltage(3) == Approx(0.0)); // below offset - would go negative
}

TEST_CASE("Hl2NativeSwrCalculator::ScaledVoltage matches the real reference HERMESLITE formula", "[protocol]") {
    // (adc - 6) / 4095.0 * 3.3, per the reference implementation's own
    // HERMESLITE case (also identical to RawForwardPowerWatts's own
    // intermediate volts computation in radio_constants.hpp).
    int adc = 2054;
    double expected = (2054 - 6) / 4095.0 * 3.3;
    REQUIRE(Hl2NativeSwrCalculator::ScaledVoltage(adc) == Approx(expected).margin(0.000001));
}

TEST_CASE("Hl2NativeSwrCalculator::Compute normal case matches (Ef+Er)/(Ef-Er)", "[protocol]") {
    // A real, moderate mismatch: Ef=2.0V, Er=0.2V -> SWR = 2.2/1.8 = 1.222...
    double swr = Hl2NativeSwrCalculator::Compute(2.0, 0.2);
    REQUIRE(swr == Approx(2.2 / 1.8).margin(0.000001));
    REQUIRE(swr >= 1.0);
}

TEST_CASE("Hl2NativeSwrCalculator::Compute idle/zero-power case returns perfect-match 1.0", "[protocol]") {
    // No RF present at all - Ef=0, Er=0. reflectedVolts >= forwardVolts
    // (0 >= 0) hits the guard, matching the reference implementation's
    // own clamp-to-1.0 rather than a divide-by-zero NaN.
    REQUIRE(Hl2NativeSwrCalculator::Compute(0.0, 0.0) == Approx(1.0));
}

TEST_CASE("Hl2NativeSwrCalculator::Compute reports a total mismatch (not a perfect match) when reflected >= forward", "[protocol]") {
    // All the power coming back is an open / short / missing antenna. It used to be clamped to 1.0 (paints green, and the SWR
    // trip never fired); with real forward power it now reports the cap.
    REQUIRE(Hl2NativeSwrCalculator::Compute(1.0, 1.0) == Approx(Hl2NativeSwrCalculator::MaxReportedSwr)); // exactly equal
    REQUIRE(Hl2NativeSwrCalculator::Compute(1.0, 1.5) == Approx(Hl2NativeSwrCalculator::MaxReportedSwr)); // reflected > forward
}

TEST_CASE("Hl2NativeSwrCalculator::Compute does not call a dead short at very low forward voltage", "[protocol]") {
    // Between "some signal" and "clearly present", ADC offsets can make reflected look as big as forward: that stays 1.0.
    REQUIRE(Hl2NativeSwrCalculator::Compute(0.1, 0.12) == Approx(1.0));
    // Below the measurable floor there is nothing to measure at all, whatever the reflected leg says.
    REQUIRE(Hl2NativeSwrCalculator::Compute(0.01, 0.005) == Approx(1.0));
    REQUIRE(Hl2NativeSwrCalculator::Compute(0.03, 0.0) == Approx(1.0));
    // Just above the floor a normal ratio is computed.
    REQUIRE(Hl2NativeSwrCalculator::Compute(0.1, 0.02) == Approx(0.12 / 0.08));
}

TEST_CASE("Hl2NativeSwrCalculator::HasForwardSignal is the sweep's validity check", "[protocol]") {
    REQUIRE_FALSE(Hl2NativeSwrCalculator::HasForwardSignal(0.0));
    REQUIRE_FALSE(Hl2NativeSwrCalculator::HasForwardSignal(0.049));
    REQUIRE(Hl2NativeSwrCalculator::HasForwardSignal(0.05));
    REQUIRE(Hl2NativeSwrCalculator::HasForwardSignal(2.0));
    REQUIRE_FALSE(Hl2NativeSwrCalculator::HasForwardSignal(std::numeric_limits<double>::quiet_NaN()));
    // Raw counts: 0 counts (no drive) has no signal; a normal TUNE reading does.
    REQUIRE_FALSE(Hl2NativeSwrCalculator::HasForwardSignal(Hl2NativeSwrCalculator::ScaledVoltage(6)));
    REQUIRE(Hl2NativeSwrCalculator::HasForwardSignal(Hl2NativeSwrCalculator::ScaledVoltage(2000)));
}

TEST_CASE("Hl2NativeSwrCalculator::Compute clamps to 1.0 for negative or non-finite inputs", "[protocol]") {
    REQUIRE(Hl2NativeSwrCalculator::Compute(-1.0, 0.2) == Approx(1.0));
    REQUIRE(Hl2NativeSwrCalculator::Compute(2.0, -0.2) == Approx(1.0));
    REQUIRE(Hl2NativeSwrCalculator::Compute(std::numeric_limits<double>::quiet_NaN(), 0.2) == Approx(1.0));
    REQUIRE(Hl2NativeSwrCalculator::Compute(2.0, std::numeric_limits<double>::infinity()) == Approx(1.0));
}

TEST_CASE("Hl2NativeSwrCalculator::Compute never returns below 1.0 even for a near-perfect match", "[protocol]") {
    // Ef slightly above Er but very close - real SWR just over 1.0, should
    // NOT get clamped away (only genuinely <1.0 or non-physical results
    // clamp).
    double swr = Hl2NativeSwrCalculator::Compute(3.30, 3.29);
    REQUIRE(swr > 1.0);
    REQUIRE(swr == Approx((3.30 + 3.29) / (3.30 - 3.29)).margin(0.0001));
}

TEST_CASE("Hl2NativeSwrCalculator::ComputeFromRawAdc round-trips through ScaledVoltage before Compute", "[protocol]") {
    // Equal forward/reflected raw counts with real forward power are a total mismatch through the raw-ADC path too.
    REQUIRE(Hl2NativeSwrCalculator::ComputeFromRawAdc(2000, 2000) == Approx(Hl2NativeSwrCalculator::MaxReportedSwr));
    // ...and no drive at all (counts at the offset) is "nothing to report", not a mismatch.
    REQUIRE(Hl2NativeSwrCalculator::ComputeFromRawAdc(6, 6) == Approx(1.0));

    // A real forward/reflected pair with genuine mismatch, cross-checked
    // against calling ScaledVoltage/Compute manually.
    int fwdAdc = 2500;
    int revAdc = 300;
    double expected = Hl2NativeSwrCalculator::Compute(
        Hl2NativeSwrCalculator::ScaledVoltage(fwdAdc), Hl2NativeSwrCalculator::ScaledVoltage(revAdc));
    REQUIRE(Hl2NativeSwrCalculator::ComputeFromRawAdc(fwdAdc, revAdc) == Approx(expected));
    REQUIRE(Hl2NativeSwrCalculator::ComputeFromRawAdc(fwdAdc, revAdc) > 1.0);
}
