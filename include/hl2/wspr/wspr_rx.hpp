#pragma once

#include <array>
#include <optional>
#include <span>

#include "hl2/wspr/wspr_message.hpp"

// Original implementation of WSPR reception (2026-10-02): sync search,
// soft-symbol extraction, and a sequential decoder for the (162,81) K=32
// convolutional code described in wspr_fec.hpp/wspr_symbols.hpp.
//
// This decoder is a beam search (an "M-algorithm") over the code's tree,
// NOT the Fano sequential decoder real wsprd uses. Fano's own adaptive
// threshold-stepping search is a substantially harder thing to get
// correct from scratch than the LDPC belief-propagation decoder FT8
// needed (see ft8_ldpc.hpp) - subtle bugs in the bias term or the
// forward/backward move logic can silently produce a decoder that
// mostly-but-not-quite works. A beam search keeping the kBeamWidth
// best-scoring candidate paths at each of the 81 tree depths is a
// related, simpler member of the same sequential-decoding family: a
// real, legitimate technique, verified end-to-end against synthetic
// signals the same way as every other decoder in this codebase, but
// with less extreme weak-signal sensitivity than Fano gets WSJT-X's own
// wsprd down to roughly -34 dB SNR. Exploits the protocol's own known-
// all-zero 31-bit flush tail (see wspr_fec.hpp's ExpandTo81Bits) by
// never branching on those bits - both narrows the search and is the
// only "is this really a decode, or noise" signal available beyond the
// +64 standard-message marker bit UnpackWsprMessage already checks,
// since WSPR's own format (unlike FT8/FT4's CRC-14) has no explicit
// checksum.
namespace hl2::wspr {

struct WsprSyncCandidate {
    double frequencyHz = 0.0;
    double startTimeSeconds = 0.0;
    double score = 0.0;
};

// Searches `audio` (mono, `sampleRateHz`) for a WSPR transmission's base
// tone frequency and start time, scanning frequency over
// [freqMinHz, freqMaxHz] stepped by freqStepHz and start time over
// [expectedStartSeconds - timeSearchSeconds,
//  expectedStartSeconds + timeSearchSeconds] stepped by timeStepSeconds.
// Returns the best-scoring candidate, or std::nullopt if no time
// candidate in range leaves room for a full 162-symbol transmission
// within `audio`.
[[nodiscard]] std::optional<WsprSyncCandidate> FindWsprSync(
    std::span<const float> audio, double sampleRateHz, double freqMinHz, double freqMaxHz, double freqStepHz,
    double expectedStartSeconds, double timeSearchSeconds, double timeStepSeconds);

// Extracts 162 soft bits (positive favors data bit 1, negative favors
// data bit 0; magnitude is confidence) in INTERLEAVED order - the same
// order wspr_fec.hpp's BitReverseInterleave produces - by comparing, at
// each symbol, power at the two tones the already-known sync bit allows
// (see this file's own .cpp remarks for why only two of the four tones
// are ever ambiguous).
[[nodiscard]] std::array<float, 162> ComputeWsprSoftBits(
    std::span<const float> audio, double sampleRateHz, const WsprSyncCandidate& sync);

// The literal inverse of wspr_fec.hpp's BitReverseInterleave, applied to
// soft (float) values instead of bits - same scan, gather instead of
// scatter.
[[nodiscard]] std::array<float, 162> DeinterleaveSoftBits(const std::array<float, 162>& interleaved);

struct WsprDecodeResult {
    std::array<bool, 81> bits{};
    float metric = 0.0f; // cumulative beam-search path metric; higher is more confident.
};

// Beam-search decode of 162 de-interleaved soft bits back to the
// original 81-bit message (50 data bits + 31 known-zero flush bits,
// which this decoder forces to zero rather than searching).
[[nodiscard]] WsprDecodeResult DecodeConvolutional(const std::array<float, 162>& softBits);

// Full pipeline: sync search, soft-bit extraction, de-interleave,
// decode, and WsprMessage unpack. Returns std::nullopt if there's not
// enough audio for a full transmission, or if the decoded bits don't
// unpack to a valid standard-format message (see UnpackWsprMessage's own
// "+64 standard-message marker bit" check) - WSPR's format has no CRC,
// so that marker-bit check is the only "not noise" signal available;
// a wrong decode that happens to also pass it is an accepted, rare,
// real limitation of this protocol, not just of this implementation.
[[nodiscard]] std::optional<WsprMessage> DecodeWsprAudio(
    std::span<const float> audio, double sampleRateHz, double freqMinHz = 1400.0, double freqMaxHz = 1600.0,
    double freqStepHz = 0.5, double expectedStartSeconds = 1.0, double timeSearchSeconds = 1.0,
    double timeStepSeconds = 0.1);

// Signal quality estimate (2026-10-02, needed for a WSPRnet.org spot
// upload - its own real "sig"/"drift" fields, confirmed against WSJT-X's
// own wsprnet.cpp source rather than guessed). An original estimate,
// NOT independently verified to match wsprd's own exact calibration
// (which depends on undocumented implementation choices on their end) -
// principled, not guaranteed bit-exact.
struct WsprSnrAndDrift {
    // Referenced to a 2500 Hz noise bandwidth, the same convention
    // wsprnet.org's own "sig" field and every WSPR client's reported SNR
    // use (WSPR's real occupied bandwidth is ~6 Hz - reporting raw,
    // un-normalized SNR would read far higher than operators expect and
    // wouldn't compare against other modes/tools).
    double snrDb = 0.0;
    // Approximate frequency drift across the transmission (the second
    // half's own best-fit frequency minus the first half's), in Hz -
    // matches "drift ... in Hz over the duration of the WSPR message"
    // (WSJT-X's own wsprnet.cpp field description).
    double driftHz = 0.0;
};

// Computes an SNR/drift estimate for an already-found sync candidate -
// call after FindWsprSync, passing the same `audio`/`sampleRateHz`.
// Reuses the exact compatible-vs-incompatible tone-power comparison
// FindWsprSync's own sync search already makes (see that function's own
// remarks): the two tones NOT consistent with the known sync bit at a
// given symbol carry no signal energy by construction, making them a
// signal-free noise sample at the same frequency region as the real
// tones, no separate "quiet channel" measurement needed.
[[nodiscard]] WsprSnrAndDrift ComputeWsprSnrAndDrift(
    std::span<const float> audio, double sampleRateHz, const WsprSyncCandidate& sync);

} // namespace hl2::wspr
