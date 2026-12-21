#pragma once

#include <span>

// Noise-floor tracking for the panadapter's "Auto AGC" (and reusable for any display noise-floor line). This
// project's own module, written from a description of what the estimate must do (2026-09-25); it holds the
// algorithm that used to live inside the main window code.
//
// Goal: follow the level of the band's background noise from the spectrum frames themselves, ignoring signals.
//
// Each call receives one spectrum frame (one dB value per display bin) and updates two numbers:
//   * quietPowerDb - a running estimate of the noise level, found by looking only at the bins that are currently
//     BELOW that estimate (the quiet ones). If enough of the display qualifies (at least `requiredFraction` of the
//     bins), the estimate moves halfway - measured in linear power, so a few loud bins cannot drag it - toward the
//     average power of the quiet bins. If too few qualify the estimate is set too low, so it creeps upward, 1 dB
//     per frame (3 dB per frame during the fast-attack window used right after Auto AGC is switched on or the mode
//     changes) until it finds the noise.
//   * smoothedDb - the value actually used. It follows quietPowerDb with an exponential approach whose speed is set
//     by `attackMs` and the REAL time elapsed since the previous frame (frames arrive at whatever rate the
//     spectrum runs, so an assumed fixed tick would make the attack time wrong). Fast attack snaps it there at once.
// Both start at -200 dB and are kept within +/-200 dB.
namespace hl2::wdsp {

struct NoiseFloorState {
    double quietPowerDb = -200.0; // running estimate from the quiet bins
    double smoothedDb = -200.0;   // attack-smoothed value handed to the AGC
};

struct NoiseFloorParams {
    double requiredFraction = 0.15; // fraction of the bins (0-1] that must be quiet before the estimate is trusted
    double attackMs = 1000.0;       // time constant of the smoothing
    double elapsedMs = 0.0;         // real time since the previous frame (0 on the first frame after (re)enable)
    bool fastAttack = false;        // creep 3 dB per frame instead of 1, and skip the smoothing (snap)
};

/// Advances the tracker by one spectrum frame. `binsDb` is the frame (dB per bin); an empty frame changes nothing.
void UpdateNoiseFloor(NoiseFloorState& state, std::span<const float> binsDb, const NoiseFloorParams& params);

} // namespace hl2::wdsp
