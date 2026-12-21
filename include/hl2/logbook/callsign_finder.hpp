#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace hl2::logbook {

/// Finds amateur-radio callsigns in a line of text, such as a live caption. Two kinds are found:
///   - written ones ("DL1ABC", "G4ABC/P", "3DA0RS"), and
///   - phonetic ones ("Golf Four Alpha Bravo Charlie", "delta lima one alpha bravo charlie", "G, 4, A, B, C"), as speech recognisers
///     write them out.
/// A candidate is only accepted when it is shaped like a callsign AND starts with a prefix the DXCC table knows, so ordinary words,
/// band names ("40m") and numbers are not reported. Results are upper case, in the order found, without duplicates.
[[nodiscard]] std::vector<std::string> FindCallsigns(std::string_view text);

/// Turns a run of phonetic words into the characters they stand for ("golf four alpha" -> "G4A"); words that are not phonetic
/// letters or digits end the run. Exposed for testing.
[[nodiscard]] std::string DecodePhonetic(std::string_view text);

} // namespace hl2::logbook
