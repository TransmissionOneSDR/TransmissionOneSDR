#pragma once

#include <string>
#include <vector>

// TCI v2.0 command parsing/formatting - this app's own implementation of
// the TCI wire syntax, verified against real TCI client behaviour rather
// than the spec PDF alone. Wire format:
//  - Command keywords are LOWERCASE on the wire in both directions;
//    parsing here is case-insensitive on input regardless.
//  - "NAME:arg1,arg2,...;" - a no-arg command is just "NAME;". A single
//    WebSocket text frame may legally carry several ';'-terminated
//    commands back to back (a real client's initialization burst does
//    this).
namespace hl2::tci {

struct TciCommand {
    std::string Name; // lowercase, e.g. "vfo"
    std::vector<std::string> Args;

    [[nodiscard]] const std::string& Arg(size_t index) const { return Args.at(index); }
    [[nodiscard]] bool ArgBool(size_t index) const;
    [[nodiscard]] int ArgInt(size_t index) const;
    [[nodiscard]] long long ArgLong(size_t index) const;
    [[nodiscard]] double ArgDouble(size_t index) const;

    /// Parses one command body (no leading/trailing ';', already split).
    [[nodiscard]] static TciCommand Parse(const std::string& body);

    /// Formats one outbound command line INCLUDING the trailing ';' -
    /// lowercase name, matching the TCI wire convention exactly (see this
    /// file's own remarks).
    [[nodiscard]] static std::string Format(const std::string& name);
    [[nodiscard]] static std::string Format(const std::string& name, const std::vector<std::string>& args);
};

/// Splits a raw WebSocket text frame into individual commands.
namespace TciMessage {
[[nodiscard]] std::vector<TciCommand> ParseAll(const std::string& raw);
} // namespace TciMessage

} // namespace hl2::tci
