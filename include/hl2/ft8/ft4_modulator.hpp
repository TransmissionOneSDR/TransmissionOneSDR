#pragma once

#include <array>
#include <complex>
#include <cstdint>
#include <vector>

// Original implementation of FT4's GFSK4 audio synthesis (2026-10-02),
// same family as ft8_modulator.hpp's GFSK8 but with FT4's own required
// constants: symbol period T = 0.048s, Gaussian pulse BT = 1 (not 2), 4
// tones (not 8), and a ramp shaped differently - FT8 tapers amplitude
// over a short T/8 fraction of its first/last symbol; FT4 instead
// dedicates two WHOLE symbol periods to ramp symbols (QEX paper: "a
// raised-cosine taper applied over the full 48ms duration of the special
// ramping symbols R"), so the ramp spans the complete first and last
// symbol rather than a slice of them.
namespace hl2::ft8 {

constexpr float kFt4SymbolPeriodSeconds = 0.048f;
constexpr float kFt4ToneSpacingHz = 1.0f / kFt4SymbolPeriodSeconds; // ~20.833 Hz

// Synthesizes the audio waveform for a full 105-symbol FT4 transmission
// (see ft4_symbols.hpp's Ft4BuildTransmittedSymbols). Returns
// `sampleRateHz * 105*kFt4SymbolPeriodSeconds` samples in [-1, 1].
/// The same transmission as complex samples (cosine, sine), for removing a decoded station from received audio. The audio above
/// is its real part.
[[nodiscard]] std::vector<std::complex<float>> GenerateFt4Phasor(const std::array<uint8_t, 105>& symbols, float baseFrequencyHz,
                                                                float sampleRateHz);

[[nodiscard]] std::vector<float> GenerateFt4Audio(const std::array<uint8_t, 105>& symbols, float baseFrequencyHz,
                                                    float sampleRateHz);

} // namespace hl2::ft8
