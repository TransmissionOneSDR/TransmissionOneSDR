#pragma once

#include <string>

#include "hl2/hardware/juma_status.hpp"

// See JumaStatus's own
// remarks for the real, bench-confirmed 13-field wire format this
// mirrors, and this class's own ParseLine remarks for the stateful
// Band/Gain debounce logic (the one genuinely tricky part of this).
namespace hl2::hardware {

/// Stateful line parser for the Juma PA100D's own real serial status
/// protocol. Band and Gain are DEBOUNCED across calls (a transient
/// differing reading is ignored unless read twice in a row) - this
/// class must be reused across an entire connection's lifetime, not
/// reconstructed per line, or the debounce state is lost.
class JumaLineParser {
public:
    /// Parses one raw status line (already stripped of the amplifier's
    /// own "\n\r" terminator by the caller's serial read framing).
    /// Returns false (no state change) if fewer than 13 colon-delimited
    /// fields are present - matches a command echo or line noise, not a
    /// real status frame.
    bool ParseLine(const std::string& raw);

    [[nodiscard]] const JumaStatus& Current() const { return _status; }

private:
    JumaStatus _status;

    // Debounce state for Band/Gain - see ParseLine's own remarks. A
    // reading matching the ALREADY-COMMITTED value resets the pending
    // count to 0 (does not count as a second transient reading of some
    // other value); two consecutive matching DIFFERING readings commit.
    int _pendingBand = 0;
    int _pendingBandCount = 0;
    int _pendingGain = 0;
    int _pendingGainCount = 0;
};

} // namespace hl2::hardware
