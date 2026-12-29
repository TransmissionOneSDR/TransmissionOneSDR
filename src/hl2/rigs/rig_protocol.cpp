#include "hl2/rigs/rig_protocol.hpp"

#include <array>
#include <cstdio>
#include <initializer_list>
#include <utility>

namespace hl2::rigs {
namespace {

constexpr std::array kModels{
    Model{"Yaesu FTDX10", Family::Yaesu, 0, 38400},
    Model{"Yaesu FTDX101D / MP", Family::Yaesu, 0, 38400},
    Model{"Yaesu FT-710", Family::Yaesu, 0, 38400},
    Model{"Yaesu FT-991A", Family::Yaesu, 0, 38400},
    Model{"Icom IC-7300", Family::Icom, 0x94, 115200},
    Model{"Icom IC-7610", Family::Icom, 0x98, 115200},
    Model{"Icom IC-705", Family::Icom, 0xA4, 115200},
    Model{"Icom IC-9700", Family::Icom, 0xA2, 115200},
    Model{"Icom IC-7100", Family::Icom, 0x88, 19200},
};

// Yaesu MD codes.
constexpr std::pair<char, Mode> kYaesuModes[] = {
    {'1', Mode::Lsb}, {'2', Mode::Usb}, {'3', Mode::Cw},   {'4', Mode::Fm},      {'5', Mode::Am},
    {'6', Mode::Rtty}, {'7', Mode::CwReverse}, {'8', Mode::DataLsb}, {'9', Mode::RttyReverse}, {'C', Mode::DataUsb},
};

// CI-V mode numbers.
constexpr std::pair<int, Mode> kIcomModes[] = {
    {0x00, Mode::Lsb}, {0x01, Mode::Usb}, {0x02, Mode::Am},        {0x03, Mode::Cw},
    {0x04, Mode::Rtty}, {0x05, Mode::Fm}, {0x07, Mode::CwReverse}, {0x08, Mode::RttyReverse},
};

constexpr int kController = 0xE0;   // the address a computer uses on CI-V

std::string Civ(int civ, std::initializer_list<int> body) {
    std::string frame{'\xFE', '\xFE', static_cast<char>(civ), static_cast<char>(kController)};
    for (const int byte : body) frame += static_cast<char>(byte);
    frame += '\xFD';
    return frame;
}

int Byte(char c) { return static_cast<unsigned char>(c); }

// Two decimal digits in a byte; -1 when it is not that.
int FromBcd(int byte) {
    const int high = byte >> 4, low = byte & 15;
    return high > 9 || low > 9 ? -1 : high * 10 + low;
}

std::optional<std::uint64_t> Number(std::string_view digits) {
    if (digits.empty() || digits.size() > 10) return std::nullopt;
    std::uint64_t value = 0;
    for (const char c : digits) {
        if (c < '0' || c > '9') return std::nullopt;
        value = value * 10 + static_cast<std::uint64_t>(c - '0');
    }
    return value;
}

std::optional<Update> ReadYaesu(std::string_view reply) {
    Update update;
    if (reply.size() == 11 && reply.starts_with("FA")) {
        const auto hz = Number(reply.substr(2));
        if (!hz || *hz < kLowestHz || *hz > kHighestHz) return std::nullopt;
        update.hz = *hz;
    } else if (reply.size() == 4 && reply.starts_with("MD0")) {
        for (const auto& [code, mode] : kYaesuModes)
            if (code == reply[3]) update.mode = mode;
        if (!update.mode) return std::nullopt;
    } else if (reply.size() == 6 && reply.starts_with("SM0")) {
        const auto level = Number(reply.substr(3));
        if (!level || *level > 255) return std::nullopt;
        update.meter = static_cast<int>(*level);
    } else if (reply.size() == 3 && reply.starts_with("TX")) {
        update.catTransmitting = reply[2] == '1';   // 2 is the radio's own microphone or key, which is left alone
    } else {
        return std::nullopt;
    }
    return update;
}

// `frame` is what lies between FE FE and FD: to, from, command, ...
std::optional<Update> ReadIcom(std::string_view frame, int civ) {
    if (frame.size() < 3) return std::nullopt;
    const int to = Byte(frame[0]), from = Byte(frame[1]), command = Byte(frame[2]);
    if (from != civ || (to != kController && to != 0x00)) return std::nullopt;   // our own echo, or another device
    const std::string_view data = frame.substr(3);
    Update update;
    if ((command == 0x03 || command == 0x00) && data.size() == 5) {   // frequency, lowest digits first
        std::uint64_t hz = 0;
        for (int i = 4; i >= 0; --i) {
            const int pair = FromBcd(Byte(data[static_cast<std::size_t>(i)]));
            if (pair < 0) return std::nullopt;
            hz = hz * 100 + static_cast<std::uint64_t>(pair);
        }
        if (hz < kLowestHz || hz > kHighestHz) return std::nullopt;
        update.hz = hz;
    } else if ((command == 0x04 || command == 0x01) && !data.empty()) {
        for (const auto& [code, mode] : kIcomModes)
            if (code == Byte(data[0])) update.mode = mode;
        if (!update.mode) return std::nullopt;
    } else if (command == 0x15 && data.size() == 3 && Byte(data[0]) == 0x02) {
        const int high = FromBcd(Byte(data[1])), low = FromBcd(Byte(data[2]));
        if (high < 0 || low < 0 || high * 100 + low > 255) return std::nullopt;
        update.meter = high * 100 + low;
    } else if (command == 0x1C && data.size() == 2 && Byte(data[0]) == 0x00) {
        update.catTransmitting = Byte(data[1]) == 1;
    } else if (command == 0x1A && data.size() >= 2 && Byte(data[0]) == 0x06) {
        update.data = Byte(data[1]) != 0;
    } else {
        return std::nullopt;
    }
    return update;
}

}  // namespace

std::span<const Model> Models() { return kModels; }

const char* ModeName(Mode mode) {
    switch (mode) {
    case Mode::Lsb: return "LSB";
    case Mode::Usb: return "USB";
    case Mode::Cw: return "CW";
    case Mode::CwReverse: return "CW-R";
    case Mode::Am: return "AM";
    case Mode::Fm: return "FM";
    case Mode::Rtty: return "RTTY";
    case Mode::RttyReverse: return "RTTY-R";
    case Mode::DataLsb: return "DATA-L";
    case Mode::DataUsb: return "DATA-U";
    }
    return "";
}

std::vector<std::string> PollCommands(Family family, int civ) {
    if (family == Family::Yaesu) return {"FA;", "MD0;", "SM0;", "TX;"};
    return {Civ(civ, {0x03}), Civ(civ, {0x04}), Civ(civ, {0x15, 0x02}), Civ(civ, {0x1C, 0x00}), Civ(civ, {0x1A, 0x06})};
}

std::string FrequencyCommand(Family family, int civ, std::uint64_t hz) {
    if (hz < kLowestHz || hz > kHighestHz) return {};
    if (family == Family::Yaesu) {
        char text[16];
        std::snprintf(text, sizeof text, "FA%09llu;", static_cast<unsigned long long>(hz));
        return text;
    }
    int pairs[5];
    for (int& pair : pairs) {
        const int two = static_cast<int>(hz % 100);
        pair = (two / 10) << 4 | (two % 10);
        hz /= 100;
    }
    return Civ(civ, {0x05, pairs[0], pairs[1], pairs[2], pairs[3], pairs[4]});
}

std::vector<std::string> ModeCommands(Family family, int civ, Mode mode) {
    if (family == Family::Yaesu) {
        for (const auto& [code, one] : kYaesuModes)
            if (one == mode) return {std::string("MD0") + code + ';'};
        return {};
    }
    const bool data = mode == Mode::DataLsb || mode == Mode::DataUsb;
    const Mode plain = mode == Mode::DataLsb ? Mode::Lsb : mode == Mode::DataUsb ? Mode::Usb : mode;
    for (const auto& [code, one] : kIcomModes)
        if (one == plain) return {Civ(civ, {0x06, code}), Civ(civ, {0x1A, 0x06, data ? 1 : 0, data ? 1 : 0})};
    return {};
}

std::string TransmitCommand(Family family, int civ, bool on) {
    if (family == Family::Yaesu) return on ? "TX1;" : "TX0;";
    return Civ(civ, {0x1C, 0x00, on ? 1 : 0});
}

std::vector<Update> Parser::Feed(std::string_view bytes) {
    _buffer += bytes;
    std::vector<Update> updates;
    const char end = _family == Family::Yaesu ? ';' : '\xFD';
    for (std::size_t at = _buffer.find(end); at != std::string::npos; at = _buffer.find(end)) {
        std::string_view reply(_buffer.data(), at);
        std::optional<Update> update;
        if (_family == Family::Yaesu) {
            update = ReadYaesu(reply);
        } else if (const auto start = reply.rfind("\xFE\xFE"); start != std::string_view::npos) {
            update = ReadIcom(reply.substr(start + 2), _civ);
        }
        if (update) updates.push_back(*update);
        _buffer.erase(0, at + 1);
    }
    if (_buffer.size() > 512) _buffer.clear();   // a port that never ends a reply must not grow this without limit
    return updates;
}

Mode WithData(Mode plain, bool data) {
    if (!data) return plain == Mode::DataLsb ? Mode::Lsb : plain == Mode::DataUsb ? Mode::Usb : plain;
    return plain == Mode::Lsb || plain == Mode::DataLsb ? Mode::DataLsb : plain == Mode::Usb || plain == Mode::DataUsb ? Mode::DataUsb : plain;
}

}  // namespace hl2::rigs
