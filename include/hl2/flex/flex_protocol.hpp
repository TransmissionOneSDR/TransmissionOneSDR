#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// FlexRadio (SmartSDR) discovery and command text. Our own code, written from the protocol's observed behaviour; see
/// docs/FLEX_SUPPORT.md for what is still unconfirmed on a real radio. No sockets here, so all of it is testable.
namespace hl2::flex {

inline constexpr std::uint16_t kDiscoveryPort = 4992;   // the radio broadcasts, we listen
inline constexpr std::uint16_t kCommandPort = 4992;     // TCP

using Fields = std::map<std::string, std::string>;       // keys in lower case

struct Radio {
    std::string serial;
    std::string model;
    std::string name;
    std::string nickname;
    std::string callsign;
    std::string version;
    std::string status;
    std::string ip;          // empty: use the address the packet came from
    std::uint16_t port = kCommandPort;
    bool inUse = false;
    Fields fields;           // everything the packet said
};

/// A discovery broadcast: space-separated key=value text, possibly behind a binary header. Nothing when there is no serial.
[[nodiscard]] std::optional<Radio> ParseDiscovery(std::string_view packet);

/// "C<sequence>|<command>\n"
[[nodiscard]] std::string Command(std::uint32_t sequence, std::string_view command);

enum class LineKind { Version, Handle, Response, Status, Message, Unknown };

struct Line {
    LineKind kind = LineKind::Unknown;
    std::uint32_t handle = 0;      // Handle and Status
    std::uint32_t sequence = 0;    // Response
    std::uint32_t code = 0;        // Response: 0 is success. Message: its number
    std::string object;            // Status: what it is about, e.g. "slice 0"
    Fields fields;                 // Status: its key=value pairs
    std::string text;              // Version, Response body, Message text; the whole line when Unknown
};

/// One line from the radio, without its line ending. Meter descriptions join their pairs with '#' instead of spaces and
/// are not taken apart yet: read them from `text`.
[[nodiscard]] Line ParseLine(std::string_view line);

/// Turns what arrives on the socket into whole lines. A line longer than 64 KiB is nonsense and is thrown away.
class LineBuffer {
public:
    [[nodiscard]] std::vector<std::string> Add(std::string_view bytes);
    void Clear();

private:
    std::string _part;
    bool _skipping = false;
};

} // namespace hl2::flex
