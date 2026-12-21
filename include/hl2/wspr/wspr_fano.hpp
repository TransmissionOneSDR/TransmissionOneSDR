#pragma once

#include <array>
#include <cstdint>

// Sequential (Fano) decoder for WSPR's rate-1/2, constraint-length-32 convolutional code (2026-10-08). Our own C++ rewrite of the Fano
// algorithm as WSPR receivers use it - the algorithm is Phil Karn KA9Q's (his 1994 fano.c, as used by WSJT-X's wsprd, GNU GPL v3) and the
// soft-decision metric table was calculated by the WSJT Development Group; see CREDITS.md. A real Fano decoder pulls far weaker WSPR
// signals out of the noise than the beam search it replaces, because it follows only the paths whose metric stays above an adaptive
// threshold and so can explore a very deep tree cheaply.
namespace hl2::wspr {

struct FanoResult {
    bool success = false;        // reached the end of the 81-bit tree within the cycle limit
    std::array<bool, 81> bits{}; // decoded bits (50 message bits, then the 31 known-zero tail bits)
    int metric = 0;              // final path metric
    unsigned cycles = 0;
};

/// `symbols`: the 162 de-interleaved soft symbols, 0..255 (128 = no information, above 128 favours a 1). `maxCyclesPerBit` limits the work;
/// `delta` is the threshold step; `bias` shifts the metric table (the tables favour 0.45).
[[nodiscard]] FanoResult FanoDecode(const std::array<uint8_t, 162>& symbols, unsigned maxCyclesPerBit = 10000, int delta = 60,
                                    double bias = 0.45);

/// WSPR's bit-reversal interleaving, applied to a 162-element vector: out[p] = in[j(p)] (the inverse of what the transmitter does).
void DeinterleaveSymbols(std::array<uint8_t, 162>& symbols);

} // namespace hl2::wspr
