#pragma once

#include <array>
#include <cstdint>
#include <vector>

// Original implementation of WSPR's 4-FSK audio synthesis (2026-10-02).
// Required protocol constants (symbol period, tone spacing) from G4JNT's
// "The WSPR Coding Process" - see wspr_message.hpp's own citation.
// Deliberately a plain rectangular-pulse continuous-phase FSK, NOT
// Gaussian-smoothed like ft8_modulator.hpp/ft4_modulator.hpp: WSPR (2008)
// predates FT4/FT8's GFSK design, and the protocol notes describe it only
// as "continuous phase 4 FSK" - unlike the FT4/FT8 QEX paper, nothing in
// the WSPR source material describes a Gaussian-smoothed pulse or an
// amplitude ramp, so neither is invented here.
namespace hl2::wspr {

constexpr double kWsprSymbolPeriodSeconds = 8192.0 / 12000.0; // ~0.6827 s
constexpr double kWsprToneSpacingHz = 12000.0 / 8192.0;        // ~1.4648 Hz

// Synthesizes the audio waveform for a full 162-symbol WSPR transmission
// (see wspr_symbols.hpp's CombineWithSync). Returns `sampleRateHz *
// 162*kWsprSymbolPeriodSeconds` samples in [-1, 1] (constant amplitude -
// see this header's own remarks on why no ramp is applied).
[[nodiscard]] std::vector<float> GenerateWsprAudio(const std::array<uint8_t, 162>& symbols, float baseFrequencyHz,
                                                     float sampleRateHz, int slowdown = 1);

// `slowdown` is 1 for WSPR-2 and 8 for WSPR-15 (2026-10-08): every symbol lasts that many times longer and the tones are that many times
// closer together, so the whole transmission takes 8 times as long (885 s) in a bandwidth of about 1 Hz.

} // namespace hl2::wspr
