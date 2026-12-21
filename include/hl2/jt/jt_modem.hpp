#pragma once

#include <array>
#include <string>
#include <vector>

#include "hl2/jt/jt_codec.hpp"

// JT9 and JT65 audio: the modulators and the whole-minute decoders (2026-11-01). Our own C++ rewrite, written from reading WSJT-X's `lib` sources (GNU GPL v3, the WSJT
// Development Group, Joe Taylor K1JT et al.; see CREDITS.md) and the published protocol descriptions: the symbol layouts and tables are theirs, the signal search and
// the soft-symbol scaling follow their symspec2 and sync ideas but are written fresh and simpler (no drift tracking, no deep search). Both modes are 60-second
// transmissions that start one second into the UTC minute, so a decoder is given the audio of a whole minute at 12 kHz with sample 0 at the start of the minute.
namespace hl2::jt {

constexpr double kJtSampleRate = 12000.0;

// JT9: 85 symbols of 6912 samples (0.576 s), nine tones 12000 / 6912 = 1.736 Hz apart; tone 0 is the sync tone and sits at the transmitted frequency.
constexpr int kJt9SymbolSamples = 6912;
constexpr double kJt9ToneSpacingHz = kJtSampleRate / kJt9SymbolSamples;

// JT65A: 126 symbols of 4096 / 11025 s (0.3715 s), 65 tones 11025 / 4096 = 2.692 Hz apart; tone 0 is the sync tone and sits at the transmitted frequency.
constexpr double kJt65SymbolSeconds = 4096.0 / 11025.0;
constexpr double kJt65ToneSpacingHz = 11025.0 / 4096.0;

/// Continuous-phase FSK audio for a transmission: tone n is sent at `frequencyHz + n * spacing`. Samples in [-1, 1] at `sampleRateHz`.
[[nodiscard]] std::vector<float> GenerateJt9Audio(const std::array<int, 85>& tones, double frequencyHz, double sampleRateHz = kJtSampleRate);
[[nodiscard]] std::vector<float> GenerateJt65Audio(const std::array<int, 126>& tones, double frequencyHz, double sampleRateHz = kJtSampleRate, int toneMultiplier = 1);

struct JtDecode {
    int mode = 9;               // 9 = JT9, 65 = JT65
    double frequencyHz = 0.0;   // the sync tone (the lowest tone), as WSJT-X shows it
    double dtSeconds = 0.0;     // start time relative to one second into the minute
    int snrDb = -30;            // in a 2500 Hz bandwidth
    std::string message;
};

struct JtDecodeOptions {
    double lowHz = 200.0;
    double highHz = 3000.0;
    int maxCandidates = 24;     // the strongest sync candidates tried
    int fanoCyclesPerBit = 20000;
    int jt65ToneMultiplier = 1;   // JT65A = 1, JT65B = 2, JT65C = 4: the tones are that many times farther apart (the symbol length is the same)
};

/// Decodes every JT9 signal it can find in one minute of 12 kHz audio (sample 0 = the start of the UTC minute). Strongest first.
[[nodiscard]] std::vector<JtDecode> DecodeJt9Minute(const std::vector<float>& audio, const JtDecodeOptions& options = {});
/// Likewise for JT65A (erasure-based Reed-Solomon decoding).
[[nodiscard]] std::vector<JtDecode> DecodeJt65Minute(const std::vector<float>& audio, const JtDecodeOptions& options = {});

} // namespace hl2::jt
