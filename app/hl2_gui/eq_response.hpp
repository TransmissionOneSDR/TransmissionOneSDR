#pragma once

// The response WDSP's equaliser is built to (2026-11-29). With the plain ten-band calls this program uses (curve degree 0),
// WDSP's eq.c joins the band levels with straight lines in dB against frequency in Hz (not against the graph's log scale),
// holds the end levels only up to the end bands, and beyond them rolls off at 80 dB per decade. WDSP's GetRXAEQDraw only
// serves its spline mode, so the same rule is worked out here; a test checks it against the receiver's real audio.

#include <span>

namespace hl2::gui {

/// The level in dB at `hz` for bands at `bandHz` (rising) set to `bandDb`, plus the preamp. 0 for no bands.
[[nodiscard]] double WdspEqResponseDb(std::span<const double> bandHz, std::span<const double> bandDb, double preampDb, double hz);

} // namespace hl2::gui
