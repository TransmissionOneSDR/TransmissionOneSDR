#pragma once

// Control of a traditional radio over its CAT port: Yaesu's ASCII commands (the current HF sets) and Icom's CI-V. This file only
// builds commands and reads replies; the serial port belongs to the window. Written from the makers' published command sets and
// NOT yet tried on any radio (2026-12-28).

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hl2::rigs {

enum class Family { Yaesu, Icom };

struct Model {
    const char* name;
    Family family;
    int civAddress;   // Icom: the radio's factory CI-V address. 0 for Yaesu.
    int baud;         // the usual setting; the radio's menu can change it
};

[[nodiscard]] std::span<const Model> Models();

/// Data is the radio's sound-card mode (DATA-L / DATA-U on Yaesu, LSB-D / USB-D on Icom).
enum class Mode { Lsb, Usb, Cw, CwReverse, Am, Fm, Rtty, RttyReverse, DataLsb, DataUsb };

[[nodiscard]] const char* ModeName(Mode mode);

constexpr std::uint64_t kLowestHz = 30'000;
constexpr std::uint64_t kHighestHz = 470'000'000;

/// What one reply said. Only the fields it carried are set.
struct Update {
    std::optional<std::uint64_t> hz;
    std::optional<Mode> mode;    // Icom: the plain mode; `data` says whether it is the data form
    std::optional<bool> data;    // Icom only
    std::optional<int> meter;    // signal meter, 0 to 255
    std::optional<bool> catTransmitting;   // Yaesu: transmitting because a CAT command asked. Icom: transmitting.
};

/// The commands to send. `civ` is the Icom address in use and is ignored for Yaesu.
[[nodiscard]] std::vector<std::string> PollCommands(Family family, int civ);
[[nodiscard]] std::string FrequencyCommand(Family family, int civ, std::uint64_t hz);   // empty when hz is out of range
[[nodiscard]] std::vector<std::string> ModeCommands(Family family, int civ, Mode mode);
[[nodiscard]] std::string TransmitCommand(Family family, int civ, bool on);

/// Gathers the bytes from the port into replies.
class Parser {
public:
    Parser(Family family, int civ) : _family(family), _civ(civ) {}
    [[nodiscard]] std::vector<Update> Feed(std::string_view bytes);

private:
    Family _family;
    int _civ;
    std::string _buffer;
};

/// Icom reports the mode and the data setting apart: the two as one Mode.
[[nodiscard]] Mode WithData(Mode plain, bool data);

}  // namespace hl2::rigs
