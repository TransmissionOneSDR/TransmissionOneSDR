#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "hl2/jtty/jtty_fec.hpp"

// JTTY source coding (2026-10-08): what the 34 payload bits of a frame mean. Our own C++ implementation of the grammar
// published by the WSJT Development Group in WSJT-X 3.2.0-rc1 (lib/jtty/jtty_source_encoding.txt and jtty_source_codec.f90;
// GNU GPL v3) - the bit layouts, alphabet and phrase table are required protocol constants and are credited in CREDITS.md.
//
// A frame's 34 bits are: bits 1-32 the source word, bit 33 reserved (zero), bit 34 end-of-message. The two lowest bits of the
// word (i2) pick the kind of atom:
//   i2 = 0 or 1  a call-sign action (CQ K1ABC CQ, K1ABC, TU K1ABC CQ, K1ABC TU, K1ABC AGN?, TU NOW K1ABC)
//   i2 = 2       STRUCT30, a typed contest exchange (serial number, state, zone, grid, control phrase ...)
//   i2 = 3       TEXT5, five six-bit characters of free text
//
// The Field Day exchange ("1D EMA": a count, a class A-F and one of the 86 registered ARRL/RAC sections) is supported both ways.
namespace hl2::jtty {

enum class AtomKind { Call, ExchNum, ExchLoc, ExchPair, ExchNumTime, Control, Grid4, Text5 };

// Call actions (Atom::subtype for AtomKind::Call).
enum CallAction { kCq = 0, kCall = 1, kTuCq = 2, kCallTu = 3, kCallAgn = 4, kTuNow = 5 };
// Number kinds (Atom::subtype for AtomKind::ExchNum).
enum NumberKind { kSerial = 0, kCqZone = 1, kItuZone = 2, kAge = 3, kPower = 4, kCheck = 5, kLicenseYear = 6, kGenericNumber = 7 };
// Location kinds (Atom::subtype for AtomKind::ExchLoc).
enum LocationKind { kStateProvince = 0, kSection = 1, kCountryPrefix = 2, kGenericQth = 3, kAdminCode = 4 };
// Pair schemas (Atom::subtype for AtomKind::ExchPair).
enum PairSchema { kZoneLoc3 = 0, kClassSection = 1 };

struct Atom {
    AtomKind kind = AtomKind::Text5;
    int subtype = 0;  // call action / number kind / location kind / pair schema / control phrase number
    int role = 0;     // 0 = field only, 1 = full exchange (rendered with a leading "599 ")
    int value = 0;    // number / zone / count / serial
    int value2 = 0;   // section number / minute of day
    std::string text; // call sign, 2-3 character token, class letter, grid, or the five TEXT5 characters
};

/// The words for the registered control phrases (index = Atom::subtype for AtomKind::Control).
extern const char* const kControlPhrases[18];

/// The 64-character TEXT5 alphabet.
extern const char kTextAlphabet[65];

/// Atom -> 32-bit source word; nullopt when the atom is not valid (bad call, out-of-range number ...).
[[nodiscard]] std::optional<uint32_t> PackAtom(const Atom& atom);

/// 32-bit source word -> atom; nullopt when the word is not a valid atom (reserved or unassigned values, all zero ...).
[[nodiscard]] std::optional<Atom> UnpackAtom(uint32_t word);

/// The exact text an atom stands for, e.g. "CQ K1ABC CQ", "599 123", "AGN?". TEXT5 gives its five characters (padding included).
[[nodiscard]] std::optional<std::string> RenderAtom(const Atom& atom);

/// Source word + end-of-message flag <-> the 34 payload bits.
[[nodiscard]] Payload MakePayload(uint32_t word, bool endOfMessage);
/// False when the reserved bit is set; otherwise fills `word` and `endOfMessage`.
[[nodiscard]] bool SplitPayload(const Payload& payload, uint32_t& word, bool& endOfMessage);

/// Text the operator typed -> the atoms (one per frame) that send it with the fewest frames. Letters are upper-cased, repeated
/// spaces dropped and characters outside the alphabet sent as '#'. Empty when the text is empty or would need more than 16 frames.
[[nodiscard]] std::vector<Atom> PackText(const std::string& text);

/// Atoms -> the 34-bit payloads, the last one flagged end-of-message. Empty if any atom is invalid.
[[nodiscard]] std::vector<Payload> AtomsToPayloads(const std::vector<Atom>& atoms);

/// The accumulated text of a message's atoms: structured atoms add a following space, TEXT5 is appended as is; the trailing
/// space or padding is dropped and the result is cut at 80 characters.
[[nodiscard]] std::string ComposeMessageText(const std::vector<Atom>& atoms);

/// Received text as it should be shown (2026-12-04). WSJT-X 3.3 can send while the operator is still typing and fills the
/// pauses with "<<<<<" frames. Each run of those blocks, with the blanks around it, becomes one space; then the text is
/// trimmed and runs of blanks become one space. The rule is WSJT-X's (lib/jtty/jtty_filler.f90, 3.3.0-beta11).
[[nodiscard]] std::string StripFillerText(const std::string& text);

} // namespace hl2::jtty
