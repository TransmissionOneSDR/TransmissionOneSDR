#pragma once

#include <complex>
#include <vector>

// Original, minimal radix-2 Cooley-Tukey FFT (2026-10-02) - not a
// protocol-specific module (there's no FT8-required constant here, unlike
// the rest of this library), just the general-purpose transform
// ft8_rx.cpp's block detector needs. Written from scratch rather than
// linking FFTW (already vendored for WDSP) to keep hl2_ft8's own
// established "no third-party DSP dependency" principle (see hl2_ft8's
// CMakeLists.txt remarks) intact for this one additional piece.
namespace hl2::ft8 {

// In-place forward FFT. `data.size()` MUST be a power of 2 (the caller
// zero-pads; see ft8_rx.cpp's own ComputeMagnitudeSpectrum).
void Fft(std::vector<std::complex<float>>& data);

// Smallest power of 2 that is >= n.
[[nodiscard]] size_t NextPowerOfTwo(size_t n);

} // namespace hl2::ft8
