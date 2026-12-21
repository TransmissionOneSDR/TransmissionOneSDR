#pragma once

#include <complex>
#include <vector>

// Original, minimal radix-2 Cooley-Tukey FFT (2026-10-02), needed by
// wspr_rx.cpp's sync search / soft-symbol extraction. Not a WSPR-specific
// module (there's no protocol constant here) - a second copy of the exact
// same general-purpose transform hl2_ft8's own ft8_fft.hpp provides,
// deliberately duplicated rather than linked in from hl2_ft8 so hl2_wspr
// stays its own fully independent library (see hl2_wspr's own
// CMakeLists.txt remarks on why WSPR is a "genuinely separate protocol"
// from FT8/FT4, down to its FEC family) rather than gaining a cross-
// library dependency for one small, generic primitive.
namespace hl2::wspr {

// In-place forward FFT. `data.size()` MUST be a power of 2 (the caller
// zero-pads; see wspr_rx.cpp's own ComputeSymbolSpectrum).
void Fft(std::vector<std::complex<float>>& data);

// Smallest power of 2 that is >= n.
[[nodiscard]] size_t NextPowerOfTwo(size_t n);

} // namespace hl2::wspr
