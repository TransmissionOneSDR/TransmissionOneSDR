#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "hl2/cat/kenwood_cat.hpp"

// Hamlib "rigctld" network protocol (what Hamlib calls the NET rigctl rig, model 2, default port 4532), 2026-11-02 - so
// WSJT-X, JS8Call, fldigi, Log4OM, GridTracker and the other Hamlib based programs can read and tune the radio without a
// virtual COM port. Pure C++ like KenwoodCatParser (it talks to the app through the same ICatHost, so PTT still goes through
// the "Allow CAT PTT" gate): line based text, one command per line, a set command is answered "RPRT <code>", a get command
// with its value lines. Both the plain and the extended response mode ('+' lines, or ';' '|' ',' separated) are spoken. Commands: f F m M t T v V s S i I l L j J
// q, and \chk_vfo \dump_state \get_powerstat \set_powerstat \get_info; anything else gets RPRT -4 (not implemented).
namespace hl2::cat {

/// Do these first bytes of a connection come from a web browser? A page on the internet can make a browser send a request to a CAT
/// port on this PC, and the lines in its body would be obeyed as commands, so such a connection is closed unread.
[[nodiscard]] bool LooksLikeWebRequest(std::string_view firstBytes);

class RigctlParser {
public:
    explicit RigctlParser(ICatHost& host, int portIndex = 3) : _host(host), _port(portIndex) {}

    /// Feeds raw bytes from the socket; returns one reply string per complete command line (a reply can hold several
    /// lines, each ending in '\n'). Partial lines are kept until their '\n' arrives; a runaway line is dropped.
    [[nodiscard]] std::vector<std::string> Feed(std::string_view bytes);

    /// Runs one command line (without its newline). Returns the reply text, "" when there is none.
    [[nodiscard]] std::string Execute(std::string_view line);

    /// True after the client sent q / Q / \quit: the owner should reply what Feed returned, then close the connection.
    [[nodiscard]] bool CloseRequested() const { return _closeRequested; }

    /// Forgets per-connection state (the \chk_vfo flag, a half received line); call when a new client connects.
    void Reset();

    /// Hamlib mode name for a Kenwood mode code ("" if there is none), and the reverse (0 = unknown name).
    [[nodiscard]] static std::string ModeName(int kenwoodCode);
    [[nodiscard]] static int ModeCodeFromName(std::string_view name);

private:
    [[nodiscard]] std::string ExecutePlain(std::string_view line);
    [[nodiscard]] std::string ExecuteExtended(std::string_view line, char separator);
    [[nodiscard]] std::string DumpState() const;

    ICatHost& _host;
    int _port;
    std::string _buffer;
    bool _chkVfoDone = false;
    bool _closeRequested = false;
};

} // namespace hl2::cat
