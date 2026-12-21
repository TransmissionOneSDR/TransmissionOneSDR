#include "hl2/audio/tx_deesser.hpp"

#include <cmath>
#include <numbers>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using namespace hl2::audio;

namespace {
std::vector<float> MakeSineWave(double freqHz, double sampleRate, size_t count, float amplitude = 1.0f) {
    std::vector<float> out(count);
    for (size_t i = 0; i < count; i++) {
        out[i] = amplitude * static_cast<float>(std::sin(2.0 * std::numbers::pi * freqHz * static_cast<double>(i) / sampleRate));
    }
    return out;
}
double Rms(const std::vector<float>& v) {
    double sumSq = 0.0;
    for (float s : v) sumSq += static_cast<double>(s) * s;
    return std::sqrt(sumSq / static_cast<double>(v.size()));
}
} // namespace

TEST_CASE("TxDeEsser reduces a loud tone at the sibilance center frequency", "[audio]") {
    TxDeEsser deesser(48000.0, /*centerFreqHz=*/6500.0, /*thresholdDb=*/-24.0, /*ratio=*/4.0);
    auto samples = MakeSineWave(6500.0, 48000.0, 4800, 0.8f); // loud, right at the sibilance center
    double rmsBefore = Rms(samples);
    deesser.Process(samples);
    double rmsAfter = Rms(samples);
    REQUIRE(rmsAfter < rmsBefore * 0.9);
    REQUIRE(deesser.GainReductionDb() > 0.0);
}

TEST_CASE("TxDeEsser leaves a quiet tone at the sibilance frequency essentially untouched", "[audio]") {
    TxDeEsser deesser(48000.0, /*centerFreqHz=*/6500.0, /*thresholdDb=*/-24.0, /*ratio=*/4.0);
    auto samples = MakeSineWave(6500.0, 48000.0, 4800, 0.02f); // well under threshold
    double rmsBefore = Rms(samples);
    deesser.Process(samples);
    double rmsAfter = Rms(samples);
    REQUIRE(std::abs(rmsAfter - rmsBefore) < rmsBefore * 0.2);
    REQUIRE(deesser.GainReductionDb() < 1.0);
}

TEST_CASE("TxDeEsser leaves a loud low-frequency tone (outside the sibilance band) mostly untouched", "[audio]") {
    TxDeEsser deesser(48000.0, /*centerFreqHz=*/6500.0, /*thresholdDb=*/-24.0, /*ratio=*/4.0);
    auto samples = MakeSineWave(200.0, 48000.0, 4800, 0.8f); // loud, but far from the sibilance band
    double rmsBefore = Rms(samples);
    deesser.Process(samples);
    double rmsAfter = Rms(samples);
    REQUIRE(std::abs(rmsAfter - rmsBefore) < rmsBefore * 0.15);
}
