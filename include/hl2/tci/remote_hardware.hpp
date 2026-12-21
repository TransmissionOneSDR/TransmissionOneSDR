#pragma once

#include <optional>
#include <string>
#include <vector>

#include "hl2/tci/tci_command.hpp"

// The amplifier, antenna switch and rotator as the Loupedeck CT dial sees them: one `nn_json:{"type":"hardware",...}` frame to read,
// and two commands (`nn_rot_go:azimuth;`, `nn_rot_stop;`). Pure apart from Qt's JSON codec, unit-tested. Nothing here talks to a device.
// The rotator is limited to bounded moves: there is no hold-to-turn, which would keep turning if the link dropped.
namespace hl2::tci {

struct HardwareState {
    struct Antenna {
        bool connected = false;
        bool autoMode = false;
        std::vector<std::string> labels;   // one per port: name, band, live frequency on the active port
        std::vector<bool> active;          // one per port
        std::string wifi;
        bool operator==(const Antenna&) const = default;
    } antenna;
    struct Amplifier {
        bool connected = false;
        bool operate = false;
        bool tx = false;
        int band = 0;                      // 1-9 = 160 m..10 m, 0 = unknown
        int gain = 0;                      // 1-4, 0 = unknown
        std::string frequency;
        std::string forward;               // "Fwd 0 W    SWR 1.0:1"
        std::string supply;                // "PA 35.0 C    13.8 V    2.0 A    Fan: Slow"
        bool operator==(const Amplifier&) const = default;
    } amp;
    struct Rotator {
        bool connected = false;
        bool demo = false;
        bool azimuthKnown = false;
        int azimuthDeg = 0;
        bool hasTarget = false;
        int targetDeg = 0;
        bool operator==(const Rotator&) const = default;
    } rotator;
    bool operator==(const HardwareState&) const = default;
};

[[nodiscard]] std::string EncodeHardwareState(const HardwareState& state);

enum class HardwareAction { RotatorGo, RotatorStop };
struct HardwareCommand {
    HardwareAction action = HardwareAction::RotatorStop;
    int value = 0;   // azimuth
    bool operator==(const HardwareCommand&) const = default;
};

/// Reads `nn_rot_go` (azimuth 0-359) or `nn_rot_stop`. nullopt if it is neither or the value is out of range.
[[nodiscard]] std::optional<HardwareCommand> ParseHardwareCommand(const TciCommand& cmd);

} // namespace hl2::tci
