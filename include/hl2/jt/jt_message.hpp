#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

// The 72-bit message format shared by WSJT-X's JT9, JT65 and JT4 modes (2026-11-01). Our own C++ rewrite, written from reading WSJT-X's `lib/packjt.f90`
// (GNU GPL v3, the WSJT Development Group, Joe Taylor K1JT et al.; see CREDITS.md): a standard message is two 28-bit callsigns and a 15-bit grid / report, or
// "CQ", "QRZ" or "DE" in place of the first callsign; anything else is free text of up to 13 characters (a flag in the grid field says so).
// Not supported yet: callsigns with a prefix or suffix (PJ4/K1ABC, K1ABC/P) - they are sent as free text when they fit and otherwise refused.
namespace hl2::jt {

/// The 72 message bits as twelve 6-bit words (the order WSJT-X uses: first 6 bits first).
using MessageWords = std::array<uint8_t, 12>;

/// Packs a message ("CQ K1ABC FN42", "K1ABC W9XYZ -15", "TNX BOB 73"...). Upper-case, single spaces; returns nullopt when it cannot be sent at all.
[[nodiscard]] std::optional<MessageWords> PackMessage(const std::string& text);

/// The message text for twelve decoded 6-bit words, or "" when they do not make a valid message (a callsign or grid out of range).
[[nodiscard]] std::string UnpackMessage(const MessageWords& words);

} // namespace hl2::jt
