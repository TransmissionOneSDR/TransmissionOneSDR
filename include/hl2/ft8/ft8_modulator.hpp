#pragma once

#include <array>
#include <complex>
#include <cstdint>
#include <vector>

// Original implementation of FT8's GFSK8 audio synthesis (2026-10-02,
// continuing the "bring digital modes into our app natively" work). The
// symbol period (T = 0.160 s), modulation index (h = 1), tone count (8),
// and Gaussian pulse shape bandwidth-time product (BT = 2) are REQUIRED
// protocol constants (QEX paper Table 4, Section 5). The Gaussian pulse's
// own closed form (an erf difference) and the continuous-phase-FSK
// integration it feeds are the paper's published Equations 1-3, not
// ported from any implementation of them.
namespace hl2::ft8 {

constexpr float kFt8SymbolPeriodSeconds = 0.160f;
constexpr float kFt8ToneSpacingHz = 1.0f / kFt8SymbolPeriodSeconds; // 6.25 Hz

// Synthesizes the audio waveform for a full 79-symbol FT8 transmission
// (see ft8_symbols.hpp's BuildTransmittedSymbols): continuous-phase 8-tone
// FSK, Gaussian-smoothed (BT=2) frequency transitions, with the tone for
// symbol value 0 at `baseFrequencyHz` and successive tones spaced
// kFt8ToneSpacingHz apart, plus the paper's own 20 ms raised-cosine
// amplitude ramp at the start and end. Returns `sampleRateHz *
// 79*kFt8SymbolPeriodSeconds` samples in [-1, 1].
/// The same transmission as complex samples (cosine, sine), for removing a decoded station from received audio. The audio above
/// is its real part.
[[nodiscard]] std::vector<std::complex<float>> GenerateFt8Phasor(const std::array<uint8_t, 79>& symbols, float baseFrequencyHz,
                                                                float sampleRateHz);

[[nodiscard]] std::vector<float> GenerateFt8Audio(const std::array<uint8_t, 79>& symbols, float baseFrequencyHz,
                                                    float sampleRateHz);

} // namespace hl2::ft8
