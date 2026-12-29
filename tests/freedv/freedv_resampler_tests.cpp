#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <vector>

#include "hl2/freedv/freedv_resampler.hpp"

using namespace hl2::freedv;

namespace {
std::vector<float> MakeSine(int rateHz, double freqHz, double durationSec, float amplitude = 1.0f) {
    int n = static_cast<int>(rateHz * durationSec);
    std::vector<float> out(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        out[static_cast<size_t>(i)] = amplitude * static_cast<float>(std::sin(2.0 * std::numbers::pi * freqHz * i / rateHz));
    }
    return out;
}

// Skips `skip` samples off each end - the FIR's own group delay/ring-up
// means the very start and end of a resampled block aren't representative
// of steady-state amplitude.
double TrimmedRms(const std::vector<float>& v, size_t skip) {
    if (v.size() <= 2 * skip) return 0.0;
    double sumSq = 0.0;
    size_t count = 0;
    for (size_t i = skip; i < v.size() - skip; ++i) {
        sumSq += static_cast<double>(v[i]) * v[i];
        ++count;
    }
    return std::sqrt(sumSq / static_cast<double>(count));
}
} // namespace

TEST_CASE("Resampler 48k->8k->8k->48k round trip preserves amplitude within ~1dB", "[freedv][resampler]") {
    auto input = MakeSine(48000, 1000.0, 0.5, 0.8f);

    Resampler down(48000, 8000);
    Resampler up(8000, 48000);

    std::vector<float> mid, output;
    down.Process(input, mid);
    up.Process(mid, output);

    REQUIRE(output.size() > input.size() / 2); // sanity: not silently dropping almost everything

    double inRms = TrimmedRms(input, 200);
    double outRms = TrimmedRms(output, 200);
    REQUIRE(inRms > 0.0);
    REQUIRE(outRms > 0.0);

    // create_resampleF bakes an interpolation gain of L into its own
    // filter coefficients (verified by reading resample.c's own
    // fir_bandpass call) - amplitude should be preserved with no caller
    // scaling, within ~1dB (ratio 0.89..1.12) to allow for FIR ripple.
    double ratio = outRms / inRms;
    REQUIRE(ratio > 0.89);
    REQUIRE(ratio < 1.12);
}

TEST_CASE("Resampler output sample count tracks the rate ratio with no long-run drift", "[freedv][resampler]") {
    Resampler down(48000, 8000); // L=1, M=6
    auto input = MakeSine(48000, 1000.0, 0.01, 0.5f); // one fixed 480-sample block, reused

    std::vector<float> out;
    int totalIn = 0;
    for (int call = 0; call < 200; ++call) {
        down.Process(input, out);
        totalIn += static_cast<int>(input.size());
    }

    double expected = static_cast<double>(totalIn) / 6.0; // M=6, L=1 at 48k->8k
    double actual = static_cast<double>(out.size());
    // Within a handful of samples regardless of how many calls were made -
    // phase state persists across calls (RESAMPLEF's own phnum field), so
    // this must NOT scale with call count if the wrapper is forwarding
    // that state correctly instead of resetting it.
    REQUIRE(std::abs(actual - expected) < 10.0);
}

TEST_CASE("Resampler tolerates awkward, inconsistent block sizes without crashing", "[freedv][resampler]") {
    Resampler down(48000, 8000);
    auto input = MakeSine(48000, 1000.0, 2.0, 0.5f);

    std::vector<float> out;
    size_t offset = 0;
    int blockSizes[] = {1, 7, 1023, 4096};
    int blockIdx = 0;
    while (offset < input.size()) {
        size_t n = std::min(static_cast<size_t>(blockSizes[blockIdx % 4]), input.size() - offset);
        std::span<const float> block(input.data() + offset, n);
        down.Process(block, out);
        offset += n;
        ++blockIdx;
    }

    double expected = static_cast<double>(input.size()) / 6.0;
    double actual = static_cast<double>(out.size());
    REQUIRE(std::abs(actual - expected) < 10.0);
}

TEST_CASE("Resampler::Reset clears internal state without crashing subsequent Process calls", "[freedv][resampler]") {
    Resampler r(48000, 8000);
    auto input = MakeSine(48000, 1000.0, 0.1, 0.5f);

    std::vector<float> out1;
    r.Process(input, out1);
    REQUIRE_NOTHROW(r.Reset());

    std::vector<float> out2;
    REQUIRE_NOTHROW(r.Process(input, out2));
    REQUIRE(out2.size() > 0);
}
