#include "hl2/wspr/wspr_fft.hpp"

#include <cmath>
#include <numbers>

namespace hl2::wspr {

size_t NextPowerOfTwo(size_t n) {
    size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}

void Fft(std::vector<std::complex<float>>& data) {
    const size_t n = data.size();
    if (n <= 1) return;

    // Bit-reversal permutation (n is a power of 2 - the caller's
    // contract).
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(data[i], data[j]);
    }

    // Iterative Cooley-Tukey, butterfly stages of doubling size.
    for (size_t len = 2; len <= n; len <<= 1) {
        const float angle = -2.0f * std::numbers::pi_v<float> / static_cast<float>(len);
        const std::complex<float> wStep(std::cos(angle), std::sin(angle));
        for (size_t start = 0; start < n; start += len) {
            std::complex<float> w(1.0f, 0.0f);
            for (size_t k = 0; k < len / 2; ++k) {
                const std::complex<float> u = data[start + k];
                const std::complex<float> v = data[start + k + len / 2] * w;
                data[start + k] = u + v;
                data[start + k + len / 2] = u - v;
                w *= wStep;
            }
        }
    }
}

} // namespace hl2::wspr
