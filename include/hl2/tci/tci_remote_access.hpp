#pragma once

#include <string>

// What a phone or other client that connected WITH the access token may do, the capability line the Loupedeck CT dial reads, and the
// cleaning for free text sent inside a command. Pure, Qt-free, unit-tested.
namespace hl2::tci {

/// `nn_caps:1,controls=1,settings=0,hardware=<rotator>,transmit=0;` - the dial reads "hardware" to know whether it may use the rotator.
[[nodiscard]] std::string FormatDialCapabilities(bool rotatorAllowed);
/// Free text that travels inside a command (a decode, a clip's name): no control characters or ';' ',' ':' (they would end the field or
/// the command), trimmed, at most `maxChars` bytes without cutting a UTF-8 character in half.
[[nodiscard]] std::string SanitizeWireText(const std::string& raw, size_t maxChars);

/// Commands that change how the radio is tuned or listened to - the ones the "controls" permission governs. Transmit commands
/// (trx/tune) are NOT in this list: they are governed by the remote-TX gate alone.
[[nodiscard]] bool IsControlCommand(const std::string& lowercaseName);

} // namespace hl2::tci
