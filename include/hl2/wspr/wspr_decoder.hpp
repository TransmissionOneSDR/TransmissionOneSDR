#pragma once

#include <span>
#include <vector>

#include "hl2/wspr/wspr_hash.hpp"
#include "hl2/wspr/wspr_message.hpp"

// Whole-slot WSPR decoder (2026-10-08): finds and decodes every signal in one two-minute recording, the way a real WSPR receiver
// does, instead of only the strongest one. Our own C++ following the method of WSJT-X's wsprd (K1JT, K9AN - GNU GPL v3; see
// CREDITS.md):
//   1. the recording is brought down to a 375 Hz complex baseband centred on 1500 Hz;
//   2. an averaged spectrum picks out candidate signals (peaks above the noise), strongest first;
//   3. each candidate gets a coarse, then a fine, search over time offset, frequency and linear drift, scored against the known
//      162-bit sync pattern;
//   4. soft symbols come from non-coherent (single symbol, then block) tone detection and go to a Fano sequential decoder;
//   5. each decoded signal is rebuilt and subtracted from the recording, and the search is repeated, so weaker signals hidden under or
//      next to strong ones can then be found.
// Messages of all three formats (standard, compound call, hashed call with 6-character locator) are understood; `hashes` remembers the
// calls seen so that a hashed call can be shown by name.
namespace hl2::wspr {

struct WsprSlotDecode {
    WsprMessage message;
    double centerHz = 0.0;    // audio frequency of the middle of the four tones
    double dtSeconds = 0.0;   // how much later than the nominal start (1 s into the slot) the signal began
    double snrDb = 0.0;       // in a 2500 Hz bandwidth
    double driftHz = 0.0;     // frequency change across the transmission
    double sync = 0.0;        // sync-pattern strength, 0..1
    unsigned cycles = 0;      // Fano decoder work
    bool deepDecode = false;  // found only by the deep (ordered-statistics) decoder - a weaker, less certain result
};

struct WsprDecoderOptions {
    double minOffsetHz = -110.0;   // search window around 1500 Hz
    double maxOffsetHz = 110.0;
    bool deepSearch = false;       // look at more (weaker) candidate peaks - slower, finds a few more
    unsigned maxCyclesPerBit = 10000; // Fano decoder work limit
    int passes = 3;                // search passes (later ones follow the subtraction of what was found)
    size_t maxCandidates = 80;     // cap on peaks examined per pass, strongest first
    bool wspr15 = false;           // the 15-minute mode: 8 times slower, 8 times narrower; `audio` is then 8 times as long
    int osdDepth = -1;             // deep decode for very weak signals (ordered-statistics decoding): -1 off, 0..5 how hard it tries
};

constexpr double kWsprSlotSeconds = 120.0;
constexpr double kWsprNominalStartSeconds = 1.0;
constexpr double kWspr15SlotSeconds = 900.0;
constexpr double kWspr15CentreHz = 1612.5;   // the middle of the WSPR-15 sub-band within the audio passband

/// `audio`: 12 kHz mono, starting at the beginning of the two-minute slot (or the 15-minute slot, with options.wspr15). Returns every distinct decode, in order of audio frequency.
[[nodiscard]] std::vector<WsprSlotDecode> DecodeWsprSlot(std::span<const float> audio, WsprHashTable& hashes,
                                                         const WsprDecoderOptions& options = {});

} // namespace hl2::wspr
