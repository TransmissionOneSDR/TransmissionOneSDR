#include "spoken_spot.hpp"

#include <cctype>
#include <cstdio>

namespace hl2::gui {

std::string SpokenCallsign(const std::string& callsign) {
    static const char* const letters[] = {"Alpha", "Bravo", "Charlie", "Delta", "Echo", "Foxtrot", "Golf", "Hotel", "India", "Juliett", "Kilo", "Lima", "Mike",
                                          "November", "Oscar", "Papa", "Quebec", "Romeo", "Sierra", "Tango", "Uniform", "Victor", "Whiskey", "X-ray", "Yankee", "Zulu"};
    static const char* const digits[] = {"Zero", "One", "Two", "Three", "Four", "Five", "Six", "Seven", "Eight", "Nine"};
    std::string out;
    for (const char raw : callsign) {
        const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
        const char* word = nullptr;
        if (c >= 'A' && c <= 'Z') word = letters[c - 'A'];
        else if (c >= '0' && c <= '9') word = digits[c - '0'];
        else if (c == '/') word = "stroke";
        if (!word) continue;
        if (!out.empty()) out += ' ';
        out += word;
    }
    return out;
}

std::string SpokenMode(const std::string& mode) {
    std::string m;
    for (const char c : mode) m += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (m == "AM") return "Alpha Mic";
    if (m == "FM") return "Fox Mic";
    if (m == "USB") return "Upper Side Band";
    if (m == "LSB") return "Lower Side Band";
    return mode;   // CW, FT8, RTTY and the rest are said as they are written
}

std::string WelcomePhrase(const std::string& callsign) {
    const std::string spoken = SpokenCallsign(callsign);
    if (spoken.empty()) return "Welcome to Transmission One SDR.";
    return spoken + ", welcome to Transmission One SDR.";
}

std::string NewSpotPhrase(const std::string& call, const std::optional<std::string>& country, double freqKhz, const std::string& mode, const std::string& spotter) {
    std::string phrase = "New spot. " + SpokenCallsign(call);
    if (country && !country->empty()) phrase += ", " + *country;
    {   // the frequency as this program always said it: megahertz with three decimals
        char text[48];
        std::snprintf(text, sizeof text, "%.3f", freqKhz / 1000.0);
        phrase += std::string(", ") + text + " megahertz";
    }
    if (!mode.empty()) phrase += ", " + SpokenMode(mode);
    const std::string by = SpokenCallsign(spotter);
    if (!by.empty()) phrase += ", spotted by " + by;
    return phrase + ".";
}

}  // namespace hl2::gui
