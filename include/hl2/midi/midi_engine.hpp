#pragma once

#include <array>
#include <optional>
#include <vector>

#include <QString>

#include "hl2/midi/midi_command.hpp"
#include "hl2/midi/midi_mapping.hpp"

// The rules for reading and writing MIDI messages, kept apart from the device handling so they can be tested without a
// controller. They follow how Thetis behaves (MIDI the way Thetis does it, 2026-11-27).
namespace hl2::midi {

/// One message from a controller, after any adjustments for that make of controller.
struct MidiIncoming {
    int status = 0;  // the status byte as received (type in the high half, channel in the low half)
    int channel = 0; // 0-15
    MidiMessageType type = MidiMessageType::ControlChange;
    int number = 0;  // CC or note number
    int value = 0;   // 0-127; 0 for a note being let go
};

/// The first of the controller numbers MIDI 1.0 reserves for Channel Mode messages (120-127).
inline constexpr int kFirstChannelModeNumber = 120;

/// nullopt for messages that are not a control (clock, program change, Channel Mode, a touch surface to be ignored, ...).
/// A Note Off is reported as that note with value 0.
[[nodiscard]] std::optional<MidiIncoming> DecodeMessage(const QString& deviceName, int status, int data1, int data2);

/// Direction of one wheel message: +1 up, -1 down, 0 nothing. Covers both usual styles: 1 up / 127 down, and 65 up / 63 down.
[[nodiscard]] int WheelDirection(int value);

/// How many steps one message of a VFO wheel is worth: 1, except for a Behringer CMD wheel turned quickly.
[[nodiscard]] int VfoWheelMultiplier(const QString& deviceName, int value);

/// Port names carry a number that changes when devices are plugged in a different order; mappings go by the name without it.
[[nodiscard]] QString BaseDeviceName(const QString& portName);

struct MidiOutMessage {
    std::array<unsigned char, 3> bytes{};
    /// How many of the bytes are the message: Program Change and Channel Pressure have two, the other channel messages three.
    [[nodiscard]] std::size_t Length() const {
        const int kind = bytes[0] & 0xF0;
        return kind == 0xC0 || kind == 0xD0 ? 2u : 3u;
    }
};

/// Thetis's controller-light strings: one or more groups of six hex characters (status, control, value) separated by space,
/// comma, semicolon or colon. "SS" is the received status byte, "YY" the received control number, "VV" the value, and an "X"
/// in the status the channel. Groups that are not valid are left out; `ok` (if given) says whether all of them were valid. A
/// group is always six characters; for a two-byte message (Program Change, Channel Pressure) the last two are not sent.
[[nodiscard]] std::vector<MidiOutMessage> ParseLightString(const QString& text, const MidiIncoming& incoming, int value,
                                                           bool* ok = nullptr);

/// What kind of control sent these values, used when a control is learned. The operator can change the answer.
[[nodiscard]] MidiControlType GuessControlType(MidiMessageType type, const std::vector<int>& values);

} // namespace hl2::midi
