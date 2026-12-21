#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

// Original implementation of FT8/FT4 message type 1 ("Standard Msg") source
// encoding (2026-10-02, continuing the 2026-10-01 "bring digital modes into
// our app natively" work - not a port of WSJT-X or any other existing FT8
// implementation's source). As with ft8_crc.hpp, the bit-field widths, the
// c28/g15 value ranges, and the special-token values (DE=0, QRZ=1, CQ=2 -
// see FT4_FT8_QEX.pdf Table 7) are REQUIRED protocol constants that any
// interoperable implementation must match exactly, taken from the protocol's
// own public-domain reference material (Franke/Somerville/Taylor QEX
// July/Aug 2020 paper, Table 1/2/7 and Appendix A, plus the companion
// archive's grid4_to_g15.f90 and std_call_to_c28.f90 - used only to derive
// known-correct test vectors, never ported; see ft8_message.cpp's own
// remarks for a correction found while doing that derivation).
namespace hl2::ft8 {

// Parsed, human-readable fields of a type-1 "Standard Msg" payload (Table 1
// bit-field tags: c28, r1, c28, r1, R1, g15, then i3=1). Example wire
// messages this type covers: "CQ K1JT FN20", "K1ABC W9XYZ -10",
// "K1ABC/R W9XYZ/R R EN37", "K9AN K1JT RRR".
struct StandardMessageFields {
    // call1/call2: a bare standard callsign (e.g. "K1ABC"), or one of the
    // special tokens "CQ", "DE", "QRZ" (only meaningful for call1 in
    // practice, though the bit field itself doesn't distinguish position).
    std::string call1;
    bool call1SlashR = false;
    std::string call2;
    bool call2SlashR = false;
    // Acknowledgment "R" printed before the grid/report (e.g. "R EN37",
    // "R-12").
    bool ackR = false;
    // A 4-character Maidenhead grid ("FN20"), a signal report as a signed
    // decimal string ("-10", "+02"), the literal words "RRR", "RR73", "73",
    // or "" for a blank (no grid/report/acknowledgment word at all).
    std::string gridOrReport;
};

// Call signs that do not fit the standard form (11 m calls such as "26AT715", up to 11 characters) travel two ways:
//   - message type 4 carries one such call in full and only a hash of the other; it has room for CQ, RRR, RR73, 73 or
//     nothing, so a grid typed for it is NOT sent;
//   - a signal report goes in type 1, with the long call replaced by its hash.
// A hash can only be turned back into a call that has been heard or sent before; otherwise it reads "<...>".
void RememberCall(const std::string& call);

// Whether `call` may be transmitted on this dial frequency. The encoder takes almost any letters and digits as a long
// call, so away from 11 m only standard calls and ones written with "/" pass: a mistyped call is caught, not sent.
[[nodiscard]] bool CallAllowedOn(const std::string& call, double dialHz);

// Packs `fields` into the 77-bit information payload (index 0 = first
// transmitted bit, matching ft8_crc's own bit order). Returns std::nullopt
// if call1/call2 isn't a standard callsign or recognized special token, or
// gridOrReport isn't a valid grid/report/RRR/RR73/73/blank. Callsign hash
// codes (for calls too long to fit standard encoding) and a CQ modifier
// (e.g. "CQ 123", "CQ DX") are not yet supported and are rejected the same
// way.
[[nodiscard]] std::optional<std::array<bool, 77>> PackStandardMessage(const StandardMessageFields& fields);

// Inverse of PackStandardMessage. Returns std::nullopt if the trailing i3
// tag isn't 1, or either c28 field decodes to a hash code or CQ-with-
// modifier value this implementation doesn't yet support.
[[nodiscard]] std::optional<StandardMessageFields> UnpackStandardMessage(const std::array<bool, 77>& bits);

// The 28-bit callsign field on its own (2026-10-08, added for JTTY, which reuses it for its call atoms): the packed value of a plain
// standard callsign (letters and digits only - no "/", no CQ/DE/QRZ token, no leading Q), or nullopt for anything else. The inverse returns
// nullopt for tokens, hash codes and anything that is not a standard call.
[[nodiscard]] std::optional<uint32_t> PackStandardCall28(const std::string& call);
[[nodiscard]] std::optional<std::string> UnpackStandardCall28(uint32_t c28);

} // namespace hl2::ft8
