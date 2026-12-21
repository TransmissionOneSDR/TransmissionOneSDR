#pragma once

#include <string>
#include <string_view>

namespace hl2::translate {

/// Words for speaking a status line aloud through the voice ("Announce frequency and signal"). Kept separate from the user
/// interface so the wording can be tested.

/// "7.195" -> "seven point one nine five megahertz"; trailing zeros of the fraction are dropped ("14.2" -> "fourteen point two").
/// The whole part is left as digits for the voice to read as a number ("14" is said "fourteen").
[[nodiscard]] std::string SpokenFrequency(double megahertz);

/// The operating mode as it is said: "USB" -> "upper sideband", "CWU" -> "C W", "AM" -> "A M". Unknown modes are spelled as given.
[[nodiscard]] std::string SpokenMode(std::string_view mode);

/// The signal strength as an S-meter reading from a level in dBm (S9 = -73 dBm, 6 dB per S-unit): "S seven", "S nine plus twenty dB".
[[nodiscard]] std::string SpokenSignal(double dbm);

/// "7.195 megahertz, upper sideband, signal S seven". `dbm` is skipped when `includeSignal` is false.
[[nodiscard]] std::string BuildAnnouncement(double megahertz, std::string_view mode, double dbm, bool includeSignal);

} // namespace hl2::translate
