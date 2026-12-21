#include "hl2/audio/peak_limiter.hpp"

#include <cmath>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using namespace hl2::audio;

TEST_CASE("PeakLimiter leaves samples well under threshold untouched", "[audio]") {
    PeakLimiter limiter(48000.0);
    std::vector<float> samples(64, 0.1f);
    limiter.Process(samples);
    for (float s : samples) REQUIRE(std::abs(s - 0.1f) < 0.001f);
}

TEST_CASE("PeakLimiter pulls a sustained over-threshold signal back to the ceiling", "[audio]") {
    // A long-enough constant-amplitude run gives the attack envelope time
    // to fully settle (2ms default attack at 48kHz is ~96 samples) -
    // after settling, every sample should sit right at the threshold.
    PeakLimiter limiter(48000.0, /*thresholdLinear=*/0.98f);
    std::vector<float> samples(2000, 1.35f); // matches this bug's own real measured peak
    limiter.Process(samples);
    for (size_t i = samples.size() - 100; i < samples.size(); i++) {
        REQUIRE(std::abs(samples[i]) <= 0.981f); // threshold + tiny float slack
    }
}

TEST_CASE("PeakLimiter never lets a single sample exceed the threshold, even on the very first sample", "[audio]") {
    // No settling time available here - a feedforward limiter must catch
    // even the FIRST over-threshold sample, unlike a feedback design.
    PeakLimiter limiter(48000.0, /*thresholdLinear=*/0.98f);
    std::vector<float> samples = {2.0f};
    limiter.Process(samples);
    REQUIRE(std::abs(samples[0]) <= 0.981f);
}

TEST_CASE("PeakLimiter preserves sign", "[audio]") {
    PeakLimiter limiter(48000.0, /*thresholdLinear=*/0.98f);
    std::vector<float> samples = {-1.5f};
    limiter.Process(samples);
    REQUIRE(samples[0] < 0.0f);
    REQUIRE(std::abs(samples[0]) <= 0.981f);
}

TEST_CASE("PeakLimiter releases back toward unity gain once the signal drops back under threshold", "[audio]") {
    PeakLimiter limiter(48000.0, /*thresholdLinear=*/0.98f, /*attackMs=*/2.0, /*releaseMs=*/80.0);
    std::vector<float> loud(2000, 1.35f);
    limiter.Process(loud); // drives gain reduction in, envelope settles

    std::vector<float> quiet(10000, 0.1f); // long enough for an 80ms release to mostly recover at 48kHz
    limiter.Process(quiet);
    // Should have recovered close to unity gain (0.1 in, ~0.1 out) by the end.
    REQUIRE(std::abs(quiet.back() - 0.1f) < 0.01f);
}
