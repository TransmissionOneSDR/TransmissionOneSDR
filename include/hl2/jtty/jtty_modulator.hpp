#pragma once

#include <cstdint>
#include <vector>

#include "hl2/jtty/jtty_fec.hpp"

// JTTY audio synthesis (2026-10-08): 4-tone Gaussian-filtered FSK, one tone per 32 ms symbol (31.25 baud), the tone spacing equal
// to the baud rate (modulation index 1), Gaussian bandwidth-time product 2, with a short raised-cosine ramp at the start and end.
// Our own C++; the constants and the frequency-pulse construction follow WSJT-X 3.2.0-rc1 (lib/jtty/gen_jttywave.f90, GNU GPL v3),
// credited in CREDITS.md. A frame is 59 symbols = 1.888 s; a message is one to sixteen frames sent back to back.
namespace hl2::jtty {

constexpr double kBaud = 31.25;
constexpr double kSymbolSeconds = 1.0 / kBaud;                    // 0.032 s
constexpr double kFrameSeconds = kFrameSymbols * kSymbolSeconds;  // 1.888 s
constexpr double kBandwidthHz = 127.0;                            // occupied bandwidth, roughly

/// The tones (0..3) of a whole message: each payload's 59-tone frame, one after the other.
[[nodiscard]] std::vector<uint8_t> MessageTones(const std::vector<Payload>& payloads);

/// Audio for a tone sequence. The lowest tone (tone 0) sits at `baseFrequencyHz`; the four tones are 31.25 Hz apart. The sample
/// rate must make a symbol a whole number of samples (12000, 24000, 48000 ...). Peak level is 1.0.
[[nodiscard]] std::vector<float> GenerateJttyAudio(const std::vector<uint8_t>& tones, double baseFrequencyHz, double sampleRateHz);

} // namespace hl2::jtty
