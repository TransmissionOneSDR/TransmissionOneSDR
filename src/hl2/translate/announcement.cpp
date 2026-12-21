#include "hl2/translate/announcement.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace hl2::translate {

namespace {
const char* DigitWord(int d) {
    static const char* words[] = {"zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine"};
    return words[std::clamp(d, 0, 9)];
}
std::string Upper(std::string_view s) {
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c)) out.push_back(static_cast<char>(std::toupper(c)));
    }
    return out;
}
} // namespace

std::string SpokenFrequency(double megahertz) {
    char text[64];
    std::snprintf(text, sizeof text, "%.6f", std::max(0.0, megahertz));
    std::string s = text;
    const auto dot = s.find('.');
    std::string whole = s.substr(0, dot);
    std::string fraction = dot == std::string::npos ? std::string() : s.substr(dot + 1);
    while (!fraction.empty() && fraction.back() == '0') fraction.pop_back();
    std::string out = whole;
    if (!fraction.empty()) {
        out += " point";
        for (char c : fraction) {
            out += ' ';
            out += DigitWord(c - '0');
        }
    }
    return out + " megahertz";
}

std::string SpokenMode(std::string_view mode) {
    const std::string m = Upper(mode);
    if (m == "USB") return "upper sideband";
    if (m == "LSB") return "lower sideband";
    if (m == "CWU" || m == "CWL" || m == "CW") return "C W";
    if (m == "AM") return "A M";
    if (m == "SAM") return "synchronous A M";
    if (m == "FM") return "F M";
    if (m == "DIGU" || m == "DIGL") return "digital";
    if (m == "DSB") return "double sideband";
    if (m == "DRM") return "D R M";
    return std::string(mode);
}

std::string SpokenSignal(double dbm) {
    constexpr double kS9 = -73.0;
    if (dbm >= kS9 + 1.0) {
        const int over = static_cast<int>(std::lround((dbm - kS9) / 10.0)) * 10; // S9 plus 10, 20, 30 ...
        if (over <= 0) return "S nine";
        return "S nine plus " + std::to_string(std::min(over, 60)) + " dB";
    }
    const int units = static_cast<int>(std::lround((dbm - (kS9 - 8 * 6.0)) / 6.0)) + 1; // S1 = -121 dBm
    return std::string("S ") + DigitWord(std::clamp(units, 0, 9));
}

std::string BuildAnnouncement(double megahertz, std::string_view mode, double dbm, bool includeSignal) {
    std::string out = SpokenFrequency(megahertz);
    const std::string spokenMode = SpokenMode(mode);
    if (!spokenMode.empty()) out += ", " + spokenMode;
    if (includeSignal) out += ", signal " + SpokenSignal(dbm);
    return out + ".";
}

} // namespace hl2::translate
