#include "hl2/hardware/rotator_protocol.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "hl2/hardware/rotator_line_parser.hpp"

namespace hl2::hardware {

namespace {

std::string Three(int degrees) {
    char text[8];
    std::snprintf(text, sizeof text, "%03d", WrapDegrees(degrees));
    return text;
}

// The number that follows `label`, as a heading. Hamlib may report -180 to 180 and some controllers up to 450: both are wrapped.
std::optional<int> NumberAfter(const std::string& line, const std::string& label) {
    const auto at = line.find(label);
    if (at == std::string::npos) return std::nullopt;
    const char* start = line.c_str() + at + label.size();
    char* end = nullptr;
    const double value = std::strtod(start, &end);
    if (end == start || !std::isfinite(value) || value < -360.0 || value > 720.0) return std::nullopt;
    return WrapDegrees(static_cast<int>(std::lround(value)));
}

} // namespace

std::string RotatorMoveCommand(RotatorProtocol p, int degrees) {
    const int d = WrapDegrees(degrees);
    switch (p) {
    case RotatorProtocol::Gs232: return "M" + Three(d) + "\r";
    case RotatorProtocol::Dcu1: return "AP1" + Three(d) + ";AM1;";
    case RotatorProtocol::Easycomm: return "AZ" + std::to_string(d) + ".0\n";
    case RotatorProtocol::Rotctld: return "P " + std::to_string(d) + " 0\n";
    case RotatorProtocol::PstRotator: return "<PST><AZIMUTH>" + std::to_string(d) + "</AZIMUTH></PST>";
    }
    return {};
}

std::string RotatorQueryCommand(RotatorProtocol p) {
    switch (p) {
    case RotatorProtocol::Gs232: return "C\r";
    case RotatorProtocol::Dcu1: return "AI1;";
    case RotatorProtocol::Easycomm: return "AZ\n";
    case RotatorProtocol::Rotctld: return "+p\n";   // the long form: the answer names each value
    case RotatorProtocol::PstRotator: return "<PST>AZ?</PST>";
    }
    return {};
}

std::string RotatorStopCommand(RotatorProtocol p) {
    switch (p) {
    case RotatorProtocol::Gs232: return "A\r";
    case RotatorProtocol::Dcu1: return ";AS1;";   // Rotor-EZ stops on ";", Hamlib stops DCU-1 and ERC with "AS1;"
    case RotatorProtocol::Easycomm: return "SA SE\n";
    case RotatorProtocol::Rotctld: return "S\n";
    case RotatorProtocol::PstRotator: return "<PST><STOP>1</STOP></PST>";
    }
    return {};
}

std::string RotatorJogCommand(RotatorProtocol p, bool clockwise) {
    if (p == RotatorProtocol::Gs232) return clockwise ? "R\r" : "L\r";
    if (p == RotatorProtocol::Easycomm) return clockwise ? "MR\n" : "ML\n";
    return {};
}

std::optional<int> ParseRotatorReply(RotatorProtocol p, const std::string& line) {
    switch (p) {
    case RotatorProtocol::Gs232: {
        RotatorLineParser parser;
        if (!parser.ParseLine(line)) return std::nullopt;
        return WrapDegrees(parser.Current().azimuthDeg);
    }
    case RotatorProtocol::Dcu1: {
        // ";ddd", with no line end.
        std::string digits;
        for (const char c : line)
            if (std::isdigit(static_cast<unsigned char>(c))) digits += c;
        if (digits.size() < 3) return std::nullopt;
        const int value = std::atoi(digits.substr(digits.size() - 3).c_str());
        if (value > 360) return std::nullopt;
        return WrapDegrees(value);
    }
    case RotatorProtocol::Easycomm: return NumberAfter(line, "AZ");
    case RotatorProtocol::Rotctld: return NumberAfter(line, "Azimuth:");
    case RotatorProtocol::PstRotator: return NumberAfter(line, "AZ:");
    }
    return std::nullopt;
}

} // namespace hl2::hardware
