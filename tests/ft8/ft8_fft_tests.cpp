#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <cmath>
#include <numbers>

#include "hl2/ft8/ft8_fft.hpp"

using namespace hl2::ft8;

TEST_CASE("NextPowerOfTwo rounds up correctly, including already-power-of-2 inputs", "[ft8]") {
    CHECK(NextPowerOfTwo(1) == 1);
    CHECK(NextPowerOfTwo(2) == 2);
    CHECK(NextPowerOfTwo(3) == 4);
    CHECK(NextPowerOfTwo(1920) == 2048);
    CHECK(NextPowerOfTwo(4096) == 4096);
}

TEST_CASE("Fft of a single real sinusoid peaks at the right bin with the right magnitude", "[ft8]") {
    constexpr size_t kN = 1024;
    constexpr float kSampleRate = 8000.0f;
    constexpr int kBin = 50; // an arbitrary bin, not 0 or Nyquist
    const float freq = static_cast<float>(kBin) * kSampleRate / static_cast<float>(kN);

    std::vector<std::complex<float>> data(kN);
    for (size_t n = 0; n < kN; ++n) {
        data[n] = {std::cos(2.0f * std::numbers::pi_v<float> * freq * static_cast<float>(n) / kSampleRate), 0.0f};
    }
    Fft(data);

    // A real cosine at exactly bin k produces two spectral lines (at k and
    // N-k) each of magnitude N/2 - standard DFT-of-a-cosine result.
    const float expectedMag = static_cast<float>(kN) / 2.0f;
    CHECK(std::abs(data[kBin]) == Catch::Approx(expectedMag).margin(0.5f));
    CHECK(std::abs(data[kN - kBin]) == Catch::Approx(expectedMag).margin(0.5f));

    // Every other bin should be near zero (no leakage, since the signal is
    // exactly periodic in the window).
    for (size_t bin = 0; bin < kN; ++bin) {
        if (bin == kBin || bin == kN - kBin) continue;
        INFO("bin " << bin);
        CHECK(std::abs(data[bin]) < 1.0f);
    }
}

TEST_CASE("Fft matches a direct, independently-written DFT on a non-trivial small signal", "[ft8]") {
    constexpr size_t kN = 16;
    std::vector<std::complex<float>> data(kN);
    for (size_t n = 0; n < kN; ++n) data[n] = {static_cast<float>((n * 7 + 3) % 5) - 2.0f, static_cast<float>(n % 3) - 1.0f};
    std::vector<std::complex<float>> expected(kN, {0.0f, 0.0f});
    for (size_t k = 0; k < kN; ++k) {
        for (size_t n = 0; n < kN; ++n) {
            const float angle = -2.0f * std::numbers::pi_v<float> * static_cast<float>(k * n) / static_cast<float>(kN);
            expected[k] += data[n] * std::complex<float>(std::cos(angle), std::sin(angle));
        }
    }

    Fft(data);
    for (size_t k = 0; k < kN; ++k) {
        INFO("bin " << k);
        CHECK(data[k].real() == Catch::Approx(expected[k].real()).margin(0.01f));
        CHECK(data[k].imag() == Catch::Approx(expected[k].imag()).margin(0.01f));
    }
}
