#pragma once

#include <array>
#include <cstdint>

// Original implementation of WSPR's channel-symbol generation (2026-10-02)
// - merging the interleaved, FEC-encoded data bits with the protocol's
// fixed 162-bit sync vector. Required protocol constant (the sync vector
// itself) transcribed from G4JNT's "The WSPR Coding Process" - see
// wspr_message.hpp's own citation, including the cross-check against an
// independent transcription that resolved a typo in both copies of the
// source PDF text ("0.0,0" near the end of the printed table), confirmed
// correct by the fact that only one reading of it yields the protocol's
// own required total of exactly 162 values.
namespace hl2::wspr {

// Combines 162 interleaved data bits with the fixed WSPR sync vector into
// 162 four-level channel symbols (0-3): Symbol[n] = Sync[n] + 2*Data[n].
[[nodiscard]] std::array<uint8_t, 162> CombineWithSync(const std::array<bool, 162>& interleavedData);

// Read-only access to this module's own verified 162-bit sync vector
// (see this header's own citation), for wspr_rx.cpp's sync search and
// soft-symbol extraction - both need the same known Sync[n] values
// CombineWithSync used to build the transmitted symbols, to know which
// two of each symbol's four tones a given n's data bit could possibly
// be.
[[nodiscard]] const std::array<bool, 162>& WsprSyncVector();

} // namespace hl2::wspr
