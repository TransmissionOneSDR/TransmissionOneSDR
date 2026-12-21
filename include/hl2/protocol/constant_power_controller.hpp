#pragma once

#include <algorithm>
#include <cmath>

// Closed-loop constant-power control for the antenna analyzer sweep, 2026-09-21 (user: "set the power output from the
// Hermes Lite 2 to exactly 5 watts so it is a constant power delivery for every test"). Pure logic, no radio - the app
// feeds it the measured forward power (already calibrated: raw bridge -> watts -> the user's Watt Meter Trim and per-band
// PA gain) and applies the drive it returns; that is what makes it unit-testable against a simulated power amplifier.
//
// How this radio's TUNE drive works: a 4-bit hardware drive LEVEL (0..15, 16 coarse steps) and a continuous TUNE tone
// MAGNITUDE (WDSP PostGen amplitude). Output amplitude is roughly proportional to (level + 1) * magnitude, so power goes
// as its square. The controller holds the level and trims the magnitude for the fine adjustment, and only moves the
// level when the magnitude would leave its usable range. It does not need the model to be exact: every measurement
// closes the loop, so an imperfect gain estimate just costs an extra iteration.
//
// Safety: the level never exceeds the radio's own maximum (15) and the magnitude never exceeds 1.0, so the controller
// can never ask for more than the radio's normal full drive. If the target is beyond what the radio can deliver on
// that band, it stops at full drive and reports `AtLimit()` so the caller can say what it actually got.
namespace hl2::protocol {

struct ConstantPowerDrive {
    int level = 0;      // hardware drive register, 0..15
    double mag = 0.5;   // TUNE tone magnitude, kMinMag..kMaxMag
};

class ConstantPowerController {
public:
    static constexpr int kMaxLevel = 15;
    static constexpr double kMinMag = 0.05;
    static constexpr double kMaxMag = 1.0;
    /// A step never changes the amplitude by more than this factor either way, so a wrong reading cannot cause a big jump.
    static constexpr double kMaxStepFactor = 2.5;
    static constexpr double kMinStepFactor = 0.4;

    explicit ConstantPowerController(double targetWatts, double tolerance = 0.03)
        : _target(std::max(targetWatts, 0.01)), _tolerance(std::max(tolerance, 0.005)) {}

    /// Where to start: a modest drive (about a tenth of full power), or the last converged setting for the next step.
    void Seed(const ConstantPowerDrive& drive) {
        _drive.level = std::clamp(drive.level, 0, kMaxLevel);
        _drive.mag = std::clamp(drive.mag, kMinMag, kMaxMag);
        _converged = false;
        _atLimit = false;
        _iterations = 0;
    }
    [[nodiscard]] static ConstantPowerDrive ConservativeStart() { return {4, 0.5}; }

    [[nodiscard]] const ConstantPowerDrive& Current() const { return _drive; }
    [[nodiscard]] double Target() const { return _target; }
    [[nodiscard]] bool Converged() const { return _converged; }
    /// Full drive is applied and the power is still below target: the radio cannot reach the target here.
    [[nodiscard]] bool AtLimit() const { return _atLimit; }
    [[nodiscard]] int Iterations() const { return _iterations; }

    /// Feeds the power measured at Current() and returns the drive to apply next (== Current() once converged).
    ConstantPowerDrive Update(double measuredWatts) {
        _iterations++;
        const double measured = std::isfinite(measuredWatts) ? std::max(measuredWatts, 0.0) : 0.0;
        const double error = (measured - _target) / _target;
        if (std::abs(error) <= _tolerance) {
            _converged = true;
            _atLimit = false;
            return _drive;
        }
        _converged = false;

        // Power goes as amplitude squared, so the amplitude must change by sqrt(target / measured). Treat a near-zero
        // reading as "no power yet" and push up by the largest safe step rather than dividing by ~0.
        double factor = measured < 0.02 ? kMaxStepFactor : std::sqrt(_target / measured);
        factor = std::clamp(factor, kMinStepFactor, kMaxStepFactor);

        // Amplitude ~ (level + 1) * mag. Find the new (level, mag) that gives amplitude * factor.
        const double wantedAmplitude = (_drive.level + 1) * _drive.mag * factor;
        int level = _drive.level;
        double mag = wantedAmplitude / (level + 1);
        if (mag > kMaxMag) {
            // Not enough head-room at this level: the smallest higher level that fits.
            level = kMaxLevel;
            for (int l = _drive.level + 1; l <= kMaxLevel; l++) {
                if (wantedAmplitude / (l + 1) <= kMaxMag) {
                    level = l;
                    break;
                }
            }
            mag = wantedAmplitude / (level + 1);
        } else if (mag < kMinMag && level > 0) {
            // Too little at this level to trim finely: the largest lower level that still fits.
            for (int l = _drive.level - 1; l >= 0; l--) {
                level = l;
                if (wantedAmplitude / (l + 1) >= kMinMag * 2.0) break;
            }
            mag = wantedAmplitude / (level + 1);
        }
        mag = std::clamp(mag, kMinMag, kMaxMag);

        _atLimit = (level == kMaxLevel && mag >= kMaxMag - 1e-9 && measured < _target);
        _drive.level = level;
        _drive.mag = mag;
        return _drive;
    }

private:
    double _target;
    double _tolerance;
    ConstantPowerDrive _drive = ConservativeStart();
    bool _converged = false;
    bool _atLimit = false;
    int _iterations = 0;
};

} // namespace hl2::protocol
