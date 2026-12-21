#include "hl2/audio/rx_eq_analysis.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::audio {

namespace {
// Same correction posture as tx_mic_analysis.cpp's own EQ suggestion
// (partial flatten toward the mean, not a full flatten-to-zero-tilt, so a
// short/noisy measurement window can't swing any one band hard) - kept as
// its own separate, named copy rather than shared with tx_mic_analysis.cpp
// since the two modules' correction targets differ (TX flattens toward
// the OPERATOR's own current EQ baseline for a live voice signal; this
// flattens toward a flat target curve for a measured room+speaker
// response - same shape of formula, different domain, see this file's
// own header remarks on why these are deliberately separate modules).
constexpr double kEqCorrectionStrength = 0.5;
constexpr double kEqMaxCorrectionDb = 6.0;
constexpr double kEqGainMinDb = -20.0; // matches the real RX EQ spinbox range (settings_window.cpp's own gainSpin->setRange(-20, 20))
constexpr double kEqGainMaxDb = 20.0;

// Conservative fixed test-tone amplitude - see GenerateRxEqCalibrationTone's
// own header remarks for why this isn't derived from anything.
constexpr float kCalibrationToneAmplitude = 0.4f;
} // namespace

std::vector<float> GenerateRxEqCalibrationTone(double frequencyHz, double sampleRateHz, size_t sampleCount) {
    std::vector<float> out(sampleCount);
    if (sampleRateHz <= 0.0) return out;
    for (size_t i = 0; i < sampleCount; i++) {
        out[i] = kCalibrationToneAmplitude *
                 static_cast<float>(std::sin(2.0 * std::numbers::pi * frequencyHz * static_cast<double>(i) / sampleRateHz));
    }
    return out;
}

double MeasureRxEqBandRmsDb(std::span<const float> samples, size_t skipSamples) {
    if (samples.size() <= skipSamples) return -100.0;
    double sumSq = 0.0;
    size_t count = samples.size() - skipSamples;
    for (size_t i = skipSamples; i < samples.size(); i++) sumSq += static_cast<double>(samples[i]) * static_cast<double>(samples[i]);
    double rms = std::sqrt(sumSq / static_cast<double>(count));
    return rms > 0.0 ? 20.0 * std::log10(rms) : -100.0;
}

std::vector<double> ComputeRxEqCorrection(const std::vector<double>& measuredRmsDb, const std::vector<double>& currentGainsDb) {
    if (measuredRmsDb.empty() || measuredRmsDb.size() != currentGainsDb.size()) return currentGainsDb;

    double avgDb = 0.0;
    for (double db : measuredRmsDb) avgDb += db;
    avgDb /= static_cast<double>(measuredRmsDb.size());

    std::vector<double> out(currentGainsDb.size());
    for (size_t i = 0; i < currentGainsDb.size(); i++) {
        double correction = -(measuredRmsDb[i] - avgDb) * kEqCorrectionStrength;
        correction = std::clamp(correction, -kEqMaxCorrectionDb, kEqMaxCorrectionDb);
        out[i] = std::clamp(currentGainsDb[i] + correction, kEqGainMinDb, kEqGainMaxDb);
    }
    return out;
}

} // namespace hl2::audio
