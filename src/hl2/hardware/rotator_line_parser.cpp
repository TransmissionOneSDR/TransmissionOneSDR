#include "hl2/hardware/rotator_line_parser.hpp"

#include <cctype>
#include <stdexcept>

namespace hl2::hardware {

bool RotatorLineParser::ParseLine(const std::string& raw) {
    std::string digits;
    for (char c : raw) {
        if (std::isdigit(static_cast<unsigned char>(c))) digits += c;
    }
    if (digits.size() < 3) return false;

    // Last 3 digits, not the first 3 - handles both the commonly
    // documented "+0ddd" framing (a leading sign + 0 padding digit ahead
    // of the real 3-digit azimuth) and a bare "ddd" reply the same way,
    // see this class's own header remarks.
    const std::string last3 = digits.substr(digits.size() - 3);
    int az = 0;
    try {
        az = std::stoi(last3);
    } catch (const std::exception&) {
        return false;
    }
    if (az < 0 || az > 360) return false;

    _status.azimuthDeg = az;
    _status.azimuthKnown = true;
    return true;
}

} // namespace hl2::hardware
