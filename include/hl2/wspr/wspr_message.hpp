#pragma once

#include <array>
#include <optional>
#include <string>

#include "hl2/wspr/wspr_hash.hpp"

// Original implementation of WSPR's standard-message source encoding
// (2026-10-02) - not a port of WSJT-X or any other existing WSPR
// implementation's source. WSPR is a genuinely separate protocol from
// FT8/FT4 (a different author era, 2008 vs 2017/2019, and a different FEC
// family entirely - convolutional, not LDPC - see hl2_wspr's own
// CMakeLists.txt remarks for why it's its own library), so nothing here
// reuses ft8_crc.hpp/ft8_ldpc.hpp/etc.
//
// Required protocol constants (the bit-field widths, the base-37/36/10/27
// callsign radix structure, the locator/power formulas) come from the
// protocol's own public-domain reference material: Andy Talbot G4JNT's
// "The WSPR Coding Process" (June 2009, http://www.g4jnt.com/
// wspr_coding_process.pdf), written specifically to document K1JT's
// WSPR.EXE encoding for other implementers, cross-checked against an
// independent transcription (swharden.com/software/FSKview/wspr/) that
// matched character-for-character.
namespace hl2::wspr {

// A standard WSPR message: callsign + 4-character Maidenhead locator +
// power in dBm (0-60, though only values ending in 0/3/7 are selectable
// in WSJT-X's own UI - the protocol itself encodes any value in range).
// Compound callsigns, 6-character locators, and the two-transmission
// hashed-callsign sequence they require (G4JNT's own "Special Message
// Formats") are not supported yet - see PackWsprMessage's own remarks.
struct WsprMessage {
    std::string callsign;
    std::string locator;
    int powerDbm = 0;
    // 2026-10-08: 1 = standard (call, 4-character locator, power); 2 = compound call sign with a prefix or suffix and a power but no
    // locator ("PJ4/K1ABC 37"); 3 = a hash of the call sign with a 6-character locator ("<K1ABC> EN50WC 33"). Types 2 and 3 are how WSPR
    // carries calls and locators that do not fit the standard 50 bits; they are sent as a pair of transmissions.
    int type = 1;
};

// Packs `message` into the 50-bit standard-message payload (28 bits
// callsign, 15 bits locator, 7 bits power, MSB first within each field and
// overall). Returns std::nullopt if the callsign isn't a standard call
// G4JNT's own encoding supports (a single digit, whose position is at
// index 1 or 2 of the up-to-6-character call - a 2-character prefix
// containing a digit, like "4X1AB", isn't covered by this specific
// encoding and needs the compound-callsign special format instead), the
// locator isn't 4 valid Maidenhead characters, or the power is outside
// 0-60.
[[nodiscard]] std::optional<std::array<bool, 50>> PackWsprMessage(const WsprMessage& message);

// Inverse of PackWsprMessage.
[[nodiscard]] std::optional<WsprMessage> UnpackWsprMessage(const std::array<bool, 50>& bits);

// Renders `message` the way an operator reads it (e.g. "K1JT FN20 37") -
// the same "callsign locator power" form G4JNT's own text uses. Does not
// validate; PackWsprMessage is still the source of truth for whether it's
// actually encodable.
[[nodiscard]] std::string FormatWsprMessage(const WsprMessage& message);

// ---- All three WSPR message formats (2026-10-08) -------------------------------------------------------------------------

// Packs a message of any type into the 50-bit payload, by message.type. Type 1 is PackWsprMessage; type 2 needs a compound callsign
// (a 1-3 character prefix or a 1-2 character suffix around a standard call) and a power, and ignores the locator; type 3 needs a
// standard callsign (the hash of which is sent) and a 4 or 6 character locator. A power that is not one WSPR allows (a level ending in
// 0, 3 or 7 dBm) is moved to the nearest one.
[[nodiscard]] std::optional<std::array<bool, 50>> PackWsprAnyMessage(const WsprMessage& message);

struct WsprUnpacked {
    WsprMessage message;
    bool plausible = true; // false when the fields do not look like a real transmission (so a noise decode is not shown)
};

// Reads the 50-bit payload of any message type. `hashes` (may be null) lets a type 3 message show the call sign behind its hash, and is
// updated with every call sign seen in a type 1 or type 2 message. Returns nullopt when the bits cannot be a message at all.
[[nodiscard]] std::optional<WsprUnpacked> UnpackWsprAnyMessage(const std::array<bool, 50>& bits, WsprHashTable* hashes);

// Powers WSPR allows, in dBm: 0, 3, 7, 10, 13, 17, 20, ... 60.
[[nodiscard]] bool IsValidWsprPower(int dbm);

} // namespace hl2::wspr
