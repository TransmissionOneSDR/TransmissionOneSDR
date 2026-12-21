#pragma once

namespace hl2::hardware {

/// Last known state of an antenna rotator, as read back over GS-232B.
struct RotatorStatus {
    /// False until the first real azimuth reply has been parsed - lets
    /// callers (RotatorDialWidget/RotatorWindow) show "—" rather than a
    /// misleading 0° before the first poll response ever arrives.
    bool azimuthKnown = false;
    /// Compass degrees, 0-360 (360 accepted as a real reply value some
    /// controllers send for "due north via the long way round" - callers
    /// treat 360 the same as 0 for display).
    int azimuthDeg = 0;
};

} // namespace hl2::hardware
