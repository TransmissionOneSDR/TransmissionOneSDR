#pragma once

#include <cstdint>

// The same 1-10 band
// numbering scheme used by both the antenna switch (AntennaSwitchController's
// SendBand) and, per the amplifier protocol, the Juma PA100D too (though
// this project's own JumaController has no band-follow wired yet - see
// its own remarks). Not derived from hl2::gui::kBands (main_window.cpp) -
// that table is app/GUI-layer and carries this user's own per-band
// DefaultHz preferences; this one is hardware-protocol-layer and only
// needs edges, not defaults, so duplicating the plain edges here keeps
// this module free of a GUI-layer dependency.
namespace hl2::hardware {

/// Maps a frequency in Hz to the 1-10 band number both the antenna
/// switch and amplifier protocols use (160m=1 ... 10m=9, 11m/CB=10).
/// Returns 0 if the frequency doesn't fall in any of these ranges -
/// callers MUST treat 0 as "send nothing" (the antenna switch panel's own
/// Tick() returns early on band==0
/// rather than ever sending {"action":"band","band":0}).
int FreqHzToBand(uint32_t freqHz);

} // namespace hl2::hardware
