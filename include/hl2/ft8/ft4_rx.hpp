#pragma once

#include <vector>

#include "hl2/ft8/ft8_message.hpp"
#include "hl2/ft8/ft8_rx.hpp"

// FT4 receive-side synchronization and demodulation (2026-10-02) - same
// architecture and same caveats as ft8_rx.hpp (an original single-pass,
// single-symbol detector, not WSJT-X's), reusing its SyncCandidate type
// and its FFT-based block-detection approach (ft8_fft.hpp), just with
// FT4's own timing/symbol-count/Costas-array constants and the extra
// whitening-XOR step ft8_rx.cpp doesn't need.
namespace hl2::ft8 {

[[nodiscard]] std::optional<SyncCandidate> FindFt4Sync(const std::vector<float>& audio, float sampleRateHz,
                                                         double freqMinHz, double freqMaxHz, double freqStepHz,
                                                         double searchWindowSeconds, double timeStepSeconds);

[[nodiscard]] std::array<float, 174> ComputeFt4Llrs(const std::vector<float>& audio, float sampleRateHz,
                                                      const SyncCandidate& sync);

[[nodiscard]] std::optional<StandardMessageFields> DecodeFt4Audio(const std::vector<float>& audio, float sampleRateHz,
                                                                     double freqMinHz, double freqMaxHz,
                                                                     double freqStepHz, double searchWindowSeconds,
                                                                     double timeStepSeconds);

// SNR estimate - FT4's own twin of ComputeFt8Snr (ft8_rx.hpp, see its
// own remarks for the full reasoning), adapted for FT4's 4-tone/2-bit
// symbols and 87 data symbols instead of FT8's 8-tone/3-bit/58. Takes
// the raw 174-bit LDPC codeword (DecodeLdpc174's own output, BEFORE
// Ft4Whiten - whitening only applies to the 77-bit message afterward,
// never to the tone/Gray-code mapping this needs).
[[nodiscard]] double ComputeFt4Snr(const std::vector<float>& audio, float sampleRateHz, const SyncCandidate& sync,
                                     const std::array<bool, 174>& codeword);

} // namespace hl2::ft8
