#pragma once

#include <array>
#include <optional>
#include <vector>

#include "hl2/ft8/ft8_message.hpp"

// Original implementation of FT8 receive-side synchronization and
// demodulation (2026-10-02, continuing the "bring digital modes into our
// app natively" work). The QEX paper describes WSJT-X's own detection
// approach only at a conceptual level (Section 6: noncoherent block
// detection, a soft-decision metric Lj = K*(max C_i over xj=1 - max C_i
// over xj=0), multi-pass decode-and-subtract) with no bit-exact algorithm
// published - unlike the source encoding, FEC, and modulation sections,
// there is no required-constant data to match here. This module is this
// implementation's own single-pass, single-symbol (N=1) detector: it is
// not WSJT-X's noncoherent block detector, hybrid BP+OSD decoder, or
// multi-pass subtraction scheme, and will have less raw sensitivity than
// those - but it is built to the same Costas-sync-plus-soft-LLR structure
// the paper describes, and is verified end-to-end against this project's
// own ft8_modulator.cpp output (see ft8_rx_tests.cpp).
namespace hl2::ft8 {

struct SyncCandidate {
    double baseFrequencyHz = 0.0;
    double startTimeSeconds = 0.0;
    double score = 0.0;
};

// Searches `audio` for the strongest match to the FT8 Costas sync pattern
// (ft8_symbols.hpp's kCostasArray, implicitly) over the given frequency
// range and a start-time window of [-searchWindowSeconds,
// +searchWindowSeconds] around t=0, in `timeStepSeconds` steps. Returns
// std::nullopt only if the range is empty; the caller should still check
// the returned candidate's `score` against its own expectations (a weak
// or absent signal still returns *some* best-of-a-bad-lot candidate).
[[nodiscard]] std::optional<SyncCandidate> FindFt8Sync(const std::vector<float>& audio, float sampleRateHz,
                                                         double freqMinHz, double freqMaxHz, double freqStepHz,
                                                         double searchWindowSeconds, double timeStepSeconds);

// Computes soft channel LLRs for all 174 codeword bits (same sign
// convention as ft8_ldpc.hpp: positive means bit 0 is more likely) from
// the 58 data-symbol positions of `audio` at the given sync candidate,
// using single-symbol (N=1) noncoherent correlation against each of the 8
// tones and the paper's own Lj soft-metric form.
[[nodiscard]] std::array<float, 174> ComputeFt8Llrs(const std::vector<float>& audio, float sampleRateHz,
                                                      const SyncCandidate& sync);

// Full receive pipeline: sync search, LLR computation, LDPC decode, CRC
// check, and type-1 message unpacking. Returns std::nullopt if no
// candidate in range decodes to a CRC-valid type-1 message.
[[nodiscard]] std::optional<StandardMessageFields> DecodeFt8Audio(const std::vector<float>& audio, float sampleRateHz,
                                                                     double freqMinHz, double freqMaxHz,
                                                                     double freqStepHz, double searchWindowSeconds,
                                                                     double timeStepSeconds);

// SNR estimate (2026-10-02, needed for a real PSK Reporter upload - its
// own "sNR" field, confirmed against WSJT-X's own source). Referenced to
// a 2500 Hz noise bandwidth, the same convention every WSPR/FT8 tool
// uses (see hl2::wspr::ComputeWsprSnrAndDrift's own identical remarks,
// wspr_rx.hpp) - an original estimate, not verified to match WSJT-X's
// own exact calibration.
//
// Needs the ALREADY-DECODED 174-bit LDPC codeword (DecodeLdpc174's own
// output) so it knows which one of each data symbol's 8 tones was
// actually transmitted - only knowable after a successful decode, not
// during sync search. For each of the 58 data symbols: the decoded
// tone's own magnitude is the signal(+noise) sample, the other 7 tones'
// average magnitude is a signal-free noise sample at the same frequency
// region (none of them could have been the real tone, whatever the
// decode says) - the same "tones the decode rules out are a clean noise
// reference" idea ComputeWsprSnrAndDrift uses, generalized from WSPR's
// 2-tone-ambiguity case to FT8's 8-tone one.
[[nodiscard]] double ComputeFt8Snr(const std::vector<float>& audio, float sampleRateHz, const SyncCandidate& sync,
                                     const std::array<bool, 174>& codeword);

} // namespace hl2::ft8
