#pragma once

#include <optional>
#include <string>

// What each kind of rotator controller is sent and what it answers (2026-12-28), and the antenna offset and end limits. No
// ports or sockets here, so all of it is tested without hardware (RotatorController does the talking).
namespace hl2::hardware {

enum class RotatorProtocol {
    Gs232 = 0,       // Yaesu GS-232A/B and the many emulators, serial
    Dcu1 = 1,        // Hy-Gain DCU-1 and Rotor-EZ, serial
    Easycomm = 2,    // Easycomm II, serial
    Rotctld = 3,     // Hamlib's rotctld, network (TCP, port 4533) - covers the rotators Hamlib knows
    PstRotator = 4,  // PstRotator's UDP control (port 12000, answers on the port above) - covers the rotators PstRotator knows
};
constexpr int kRotatorProtocolCount = 5;

[[nodiscard]] inline bool RotatorUsesNetwork(RotatorProtocol p) { return p == RotatorProtocol::Rotctld || p == RotatorProtocol::PstRotator; }
[[nodiscard]] inline int RotatorDefaultNetworkPort(RotatorProtocol p) { return p == RotatorProtocol::PstRotator ? 12000 : 4533; }

/// The bytes to send, terminator included. Degrees are the rotator's own, 0-359.
[[nodiscard]] std::string RotatorMoveCommand(RotatorProtocol p, int degrees);
[[nodiscard]] std::string RotatorQueryCommand(RotatorProtocol p);
[[nodiscard]] std::string RotatorStopCommand(RotatorProtocol p);
/// Turn until stopped. Empty where the protocol has no such command: the caller then moves to an end limit and stops on release.
[[nodiscard]] std::string RotatorJogCommand(RotatorProtocol p, bool clockwise);
/// The heading (0-359) in one reply line, or nothing if the line is not a heading.
[[nodiscard]] std::optional<int> ParseRotatorReply(RotatorProtocol p, const std::string& line);

[[nodiscard]] inline int WrapDegrees(int degrees) { return ((degrees % 360) + 360) % 360; }

/// offsetDeg: added to the rotator's reading to give where the antenna points. minDeg/maxDeg: the rotator readings it may be
/// sent to.
struct RotatorCalibration {
    int offsetDeg = 0;
    int minDeg = 0;
    int maxDeg = 359;

    [[nodiscard]] bool Limited() const { return minDeg > 0 || maxDeg < 359; }
    [[nodiscard]] int ToAntenna(int rotatorDeg) const { return WrapDegrees(rotatorDeg + offsetDeg); }
    [[nodiscard]] int ToRotator(int antennaDeg) const { return WrapDegrees(antennaDeg - offsetDeg); }
    /// The rotator reading that points the antenna at antennaDeg, or nothing when that is outside the limits.
    [[nodiscard]] std::optional<int> Command(int antennaDeg) const {
        const int r = ToRotator(antennaDeg);
        if (r < minDeg || r > maxDeg) return std::nullopt;
        return r;
    }
};

} // namespace hl2::hardware
