#pragma once

#include <vector>

#include <QString>

// See this project's session notes for the real,
// bench-confirmed ESP32 antenna-switch WebSocket JSON protocol this
// mirrors exactly, including its deliberately quirky edge cases (bool
// coercion, growing the states array on an out-of-range single-index
// update, accumulating partial updates rather than resetting state).
namespace hl2::hardware {

/// Live antenna-switch state, accumulated across however many partial
/// JSON messages the device has sent so far. Defaults (4 unnamed ports,
/// all off) are a pre-connect placeholder state -
/// real port count/names/bands only ever GROW once the device reports
/// its own real values, never shrink.
struct AntennaSwitchState {
    bool Auto = false;
    std::vector<bool> States = std::vector<bool>(4, false);
    std::vector<QString> Names;
    std::vector<QString> Bands;
    QString Ssid;
    int Rssi = 0;
};

/// Stateful parser for the antenna switch's own real WebSocket JSON
/// protocol - NOT a stateless one-shot decoder. Every field the device
/// sends is sparse/optional per message (e.g. a relay-change push might
/// only carry `{"active":2}`), so this class holds the last-known-good
/// value of every field and only overwrites what a given message
/// actually carries - see ParseMessage's own remarks for the full
/// accumulation/growth rules, including a firmware-batching workaround:
/// a single WebSocket
/// text frame may contain multiple newline-delimited JSON objects.
class AntennaSwitchMessageParser {
public:
    /// Parses one raw WebSocket text frame. Returns true if at least
    /// one recognized field was applied (Current() changed); false if
    /// the frame carried nothing recognized at all (garbage, "{}", or a
    /// JSON array instead of an object).
    bool ParseMessage(const QString& raw);

    [[nodiscard]] const AntennaSwitchState& Current() const { return _state; }

private:
    bool ParseOne(const QString& line);

    AntennaSwitchState _state;
};

} // namespace hl2::hardware
