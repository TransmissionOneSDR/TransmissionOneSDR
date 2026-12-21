#pragma once

#include <string>

#include "hl2/hardware/rotator_status.hpp"

// Yaesu GS-232B azimuth-report parsing, 2026-09-28 - the real de facto
// standard rotator-control protocol most hobbyist/Arduino GS-232B
// emulators and commercial rotator controllers alike implement (chosen
// over a vendor-specific protocol for exactly that broad-compatibility
// reason - see RotatorController's own header remarks).
//
// Real GS-232B "C" (azimuth query) reply framing has genuine variance
// across implementations - the commonly documented form is a sign
// character then a 4-digit azimuth, e.g. "+0180\r", but plenty of clones
// reply with a bare 3-digit value ("180\r") or a labelled form ("AZ=180").
// NOT independently verified against a real rotator controller from this
// environment (no hardware connected here) - see this project's own
// standing "verify, don't guess" practice; ParseLine is deliberately
// lenient (any line with 3+ digits is accepted, taking the LAST 3 as the
// azimuth) specifically so the common framings above all parse correctly
// without needing to enumerate every known variant, but a genuinely
// unusual reply format from the user's own real controller may still need
// a look once it's actually connected.
namespace hl2::hardware {

class RotatorLineParser {
public:
    /// Parses one raw reply line (already stripped of its "\r" terminator
    /// by the caller's serial read framing). Returns false (no state
    /// change) if the line has fewer than 3 digits, or the parsed value
    /// isn't a plausible azimuth (0-360) - matches a command echo or line
    /// noise, not a real azimuth reply.
    bool ParseLine(const std::string& raw);

    [[nodiscard]] const RotatorStatus& Current() const { return _status; }

private:
    RotatorStatus _status;
};

} // namespace hl2::hardware
