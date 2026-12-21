#pragma once

#include <optional>
#include <string>

// What the voice says for a new DX spot (2026-11-22, copied from Transmission Two SDR): callsigns in the phonetic alphabet, the country, and the modes that sound badly as letters
// (AM, FM, USB, LSB) in words. The frequency keeps the way this program has always said it ("14.025 megahertz").
//   "New spot. Kilo One Alpha Bravo Charlie, United States, 14.025 megahertz, CW, spotted by Whiskey One Alpha Whiskey."
// Plain functions with no Qt in them, so they can be tested on their own.
namespace hl2::gui {

/// A callsign as the voice should say it: "K1ABC" -> "Kilo One Alpha Bravo Charlie", "/" -> "stroke". Other characters are dropped.
[[nodiscard]] std::string SpokenCallsign(const std::string& callsign);

/// AM "Alpha Mic", FM "Fox Mic", USB "Upper Side Band", LSB "Lower Side Band"; any other mode comes back as it is.
[[nodiscard]] std::string SpokenMode(const std::string& mode);

/// The whole announcement, in this order: the call (phonetic), its country, the frequency (as before: kHz / 1000 with three decimals, then "megahertz"), the mode, and who spotted it (phonetic). Anything empty is left out.
[[nodiscard]] std::string NewSpotPhrase(const std::string& call, const std::optional<std::string>& country, double freqKhz, const std::string& mode, const std::string& spotter);

/// The greeting when the app opens: "Kilo One Alpha Bravo Charlie, welcome to Transmission One SDR." With no callsign: just the welcome.
[[nodiscard]] std::string WelcomePhrase(const std::string& callsign);

}  // namespace hl2::gui
