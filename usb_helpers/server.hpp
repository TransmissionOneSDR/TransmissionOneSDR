#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF

// What the RX-888 and RTL-SDR helper programs share: the commands and messages (README.md), around one receiver.
namespace t1helper {

struct Radio {
    using Batch = std::vector<std::vector<hl2::protocol2::IqSampleF>>;   // one vector per receiver, equal lengths
    std::function<bool(std::string* error, std::string* details)> open;
    std::function<void(std::function<void(bool)>)> onOverload;
    std::function<bool(int receiverCount, std::function<void(const Batch&)>, std::string* error)> start;
    std::function<void()> stop;
    std::function<void(int receiver, std::uint32_t hz)> frequency;
    std::function<void(int db)> attenuation;
};

/// Opens the receiver, then obeys commands from standard input until it ends. Returns the program's exit code.
int Serve(const Radio& radio);

/// The value after `name` on the command line, or empty.
[[nodiscard]] std::wstring Option(int argc, wchar_t** argv, const wchar_t* name);

} // namespace t1helper
