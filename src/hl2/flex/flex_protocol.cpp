#include "hl2/flex/flex_protocol.hpp"

#include <charconv>
#include <utility>

namespace hl2::flex {

namespace {

constexpr std::size_t kLongestLine = 64 * 1024;

bool KeyChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
}

std::string Lower(std::string_view text) {
    std::string out(text);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

// The whole of `text` as a number, or nothing.
std::optional<std::uint32_t> Number(std::string_view text, int base) {
    if (base == 16 && (text.starts_with("0x") || text.starts_with("0X"))) text.remove_prefix(2);
    std::uint32_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (text.empty() || error != std::errc{} || end != text.data() + text.size()) return std::nullopt;
    return value;
}

// key=value pairs separated by spaces (or NULs). Whatever stands in front of a key that cannot be part of one is dropped.
Fields Pairs(std::string_view text) {
    Fields fields;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = at;
        while (end < text.size() && text[end] != ' ' && text[end] != '\0') ++end;
        const std::string_view token = text.substr(at, end - at);
        const std::size_t equals = token.find('=');
        if (equals != std::string_view::npos) {
            std::size_t from = equals;
            while (from > 0 && KeyChar(token[from - 1])) --from;
            if (from < equals) {
                std::string value(token.substr(equals + 1));
                for (char& c : value)
                    if (c == '\x7f') c = ' ';   // a space inside a value, which would otherwise end it
                fields[Lower(token.substr(from, equals - from))] = std::move(value);
            }
        }
        at = end + 1;
    }
    return fields;
}

std::string Get(const Fields& fields, const char* key) {
    const auto found = fields.find(key);
    return found == fields.end() ? std::string() : found->second;
}

}  // namespace

std::optional<Radio> ParseDiscovery(std::string_view packet) {
    Radio radio;
    radio.fields = Pairs(packet);
    radio.serial = Get(radio.fields, "serial");
    if (radio.serial.empty()) return std::nullopt;
    radio.model = Get(radio.fields, "model");
    radio.name = Get(radio.fields, "name");
    radio.nickname = Get(radio.fields, "nickname");
    radio.callsign = Get(radio.fields, "callsign");
    radio.version = Get(radio.fields, "version");
    radio.status = Get(radio.fields, "status");
    radio.ip = Get(radio.fields, "ip");
    radio.inUse = Get(radio.fields, "inuse") == "1" || radio.status == "In_Use";
    if (const auto port = Number(Get(radio.fields, "port"), 10); port && *port > 0 && *port <= 0xFFFF)
        radio.port = static_cast<std::uint16_t>(*port);
    return radio;
}

std::string Command(std::uint32_t sequence, std::string_view command) {
    std::string line = "C" + std::to_string(sequence) + "|";
    for (const char c : command)
        if (c != '\r' && c != '\n') line += c;   // one command, one line: a value cannot smuggle in a second command
    line += '\n';
    return line;
}

Line ParseLine(std::string_view line) {
    Line result;
    result.text = std::string(line);
    if (line.empty()) return result;
    const std::string_view rest = line.substr(1);
    const std::size_t bar = rest.find('|');

    switch (line.front()) {
    case 'V':
        result.kind = LineKind::Version;
        result.text = std::string(rest);
        break;
    case 'H':
        if (const auto handle = Number(rest, 16)) {
            result.kind = LineKind::Handle;
            result.handle = *handle;
        }
        break;
    case 'R': {
        if (bar == std::string_view::npos) break;
        const std::size_t second = rest.find('|', bar + 1);
        const auto sequence = Number(rest.substr(0, bar), 10);
        const auto code = Number(rest.substr(bar + 1, second == std::string_view::npos ? std::string_view::npos : second - bar - 1), 16);
        if (!sequence || !code) break;
        result.kind = LineKind::Response;
        result.sequence = *sequence;
        result.code = *code;
        result.text = second == std::string_view::npos ? std::string() : std::string(rest.substr(second + 1));
        break;
    }
    case 'S': {
        if (bar == std::string_view::npos) break;
        const auto handle = Number(rest.substr(0, bar), 16);
        if (!handle) break;
        result.kind = LineKind::Status;
        result.handle = *handle;
        const std::string_view body = rest.substr(bar + 1);
        // The object's name can be several words ("display pan 0x40000000"): it ends at the last space before the first '='.
        const std::size_t equals = body.find('=');
        const std::size_t space = equals == std::string_view::npos ? std::string_view::npos : body.rfind(' ', equals);
        if (space == std::string_view::npos) {
            result.object = equals == std::string_view::npos ? std::string(body) : std::string();
            result.fields = Pairs(body);
        } else {
            result.object = std::string(body.substr(0, space));
            result.fields = Pairs(body.substr(space + 1));
        }
        result.text = std::string(body);
        break;
    }
    case 'M':
        if (bar == std::string_view::npos) break;
        if (const auto number = Number(rest.substr(0, bar), 16)) {
            result.kind = LineKind::Message;
            result.code = *number;
            result.text = std::string(rest.substr(bar + 1));
        }
        break;
    default:
        break;
    }
    return result;
}

std::vector<std::string> LineBuffer::Add(std::string_view bytes) {
    std::vector<std::string> lines;
    for (const char c : bytes) {
        if (c == '\n') {
            if (!_skipping) {
                if (!_part.empty() && _part.back() == '\r') _part.pop_back();
                if (!_part.empty()) lines.push_back(_part);
            }
            _part.clear();
            _skipping = false;
        } else if (!_skipping) {
            _part += c;
            if (_part.size() > kLongestLine) {
                _part.clear();
                _skipping = true;
            }
        }
    }
    return lines;
}

void LineBuffer::Clear() {
    _part.clear();
    _skipping = false;
}

} // namespace hl2::flex
