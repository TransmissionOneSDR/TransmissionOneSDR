#include "hl2/wdsp/noise_floor_tracker.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::wdsp {

namespace {
constexpr double kMinLevelDb = -200.0;
constexpr double kMaxLevelDb = 200.0;
constexpr double kCreepDbPerFrame = 1.0;
constexpr double kFastCreepDbPerFrame = 3.0;
constexpr double kTinyPower = 1e-60; // keeps log10 finite if the average power is exactly zero

double DbToPower(double db) { return std::pow(10.0, db / 10.0); }
double PowerToDb(double power) { return 10.0 * std::log10(power + kTinyPower); }
} // namespace

void UpdateNoiseFloor(NoiseFloorState& state, std::span<const float> binsDb, const NoiseFloorParams& params) {
    if (binsDb.empty()) return;

    // How many bins must be quiet before the estimate is believed (always at least one).
    const int needed = std::max(1, static_cast<int>(static_cast<double>(binsDb.size()) * params.requiredFraction));

    // Mean power of the bins that sit below the current estimate.
    double quietPowerSum = 0.0;
    int quietCount = 0;
    for (float bin : binsDb) {
        if (static_cast<double>(bin) < state.quietPowerDb) {
            quietPowerSum += DbToPower(static_cast<double>(bin));
            ++quietCount;
        }
    }

    if (quietCount >= needed) {
        // Enough of the display is quiet: move halfway (in linear power) toward the quiet bins' mean.
        const double quietMean = quietPowerSum / static_cast<double>(quietCount);
        state.quietPowerDb = PowerToDb(0.5 * (quietMean + DbToPower(state.quietPowerDb)));
    } else {
        // Too few quiet bins, so the estimate is below the real noise: creep upward until it finds it.
        state.quietPowerDb += params.fastAttack ? kFastCreepDbPerFrame : kCreepDbPerFrame;
    }
    state.quietPowerDb = std::clamp(state.quietPowerDb, kMinLevelDb, kMaxLevelDb);

    // Smooth toward the estimate. The share of the way covered this frame is the elapsed time as a fraction of the
    // attack time (capped at all of it); fast attack takes the whole step immediately.
    const double share = params.fastAttack ? 1.0 : std::clamp(params.elapsedMs / std::max(1.0, params.attackMs), 0.0, 1.0);
    state.smoothedDb += (state.quietPowerDb - state.smoothedDb) * share;
}

} // namespace hl2::wdsp
