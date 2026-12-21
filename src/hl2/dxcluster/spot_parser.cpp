#include "hl2/dxcluster/spot_parser.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <regex>
#include <string>
#include <vector>

namespace hl2::dxcluster {

namespace {

// See this file's header remarks - std::regex's default ECMAScript grammar
// supports \s/\S/\d and lazy quantifiers, case-insensitive via icase.
const std::regex kLiveSpotPattern(
    R"(^DX\s+de\s+(\S+?):?\s+(\d[\d.]+)\s+(\S+)\s*(.*?)\s*(\d{3,4}Z?)\s*$)",
    std::regex::icase | std::regex::optimize);

const std::regex kHistorySpotPattern(
    R"(^(\d[\d.]+)\s+(\S+)\s+\d{1,2}-\w{3}-\d{4}\s+(\d{3,4}Z?)\s*(.*?)\s*<(\S+)>\s*$)",
    std::regex::icase | std::regex::optimize);

const std::regex kControlChars(R"([\x00-\x1F])", std::regex::optimize);
const std::regex kTrailingZ(R"(Z$)", std::regex::icase | std::regex::optimize);
const std::regex kDigitsOnly(R"(^\d{3,4}$)", std::regex::optimize);

// 11M widened to the full freeband allocation (25.615-27.999 MHz) - a
// spot below 26,500 kHz (a real, commonly-
// worked freeband/skip frequency) would otherwise fall through to "OTH"
// and silently vanish from the 11M band filter.
struct BandRange {
    const char* band;
    double lowKhz;
    double highKhz;
};
constexpr std::array<BandRange, 10> kBandRanges = {{
    {"160M", 1800, 2000}, {"80M", 3500, 4000}, {"40M", 7000, 7300}, {"30M", 10100, 10150},
    {"20M", 14000, 14350}, {"17M", 18068, 18168}, {"15M", 21000, 21450}, {"12M", 24890, 24990},
    {"10M", 28000, 29700}, {"11M", 25615, 27999},
}};

constexpr std::array<double, 13> kFt8Freqs = {1840, 3573, 5357, 7074, 10136, 14074, 18100, 21074, 24915, 28074, 27245, 27265, 50313};
constexpr std::array<double, 9> kFt4Freqs = {3575, 7047.5, 10140, 14080, 18104, 21140, 24919, 28180, 50318};
constexpr std::array<double, 9> kWsprFreqs = {1836.6, 3592.6, 7038.6, 10138.7, 14095.6, 18104.6, 21094.6, 24924.6, 28124.6};
constexpr std::array<double, 7> kJt65Freqs = {1838, 3570, 7076, 10139, 14076, 21076, 28076};

bool NearFreq(double f, double target) { return std::abs(f - target) < 1.5; }

template <size_t N>
bool NearAny(double f, const std::array<double, N>& freqs) {
    return std::any_of(freqs.begin(), freqs.end(), [f](double target) { return NearFreq(f, target); });
}

std::string ToUpper(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

std::string Trim(const std::string& s) {
    size_t begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

std::string Clean(const std::string& rawLine) {
    return Trim(std::regex_replace(rawLine, kControlChars, " "));
}

/// Locale-independent float parse - returns std::nullopt on any parse
/// failure or trailing garbage.
std::optional<double> TryParseInvariantDouble(const std::string& text) {
    double value = 0.0;
    auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc() || ptr != text.data() + text.size()) return std::nullopt;
    return value;
}

} // namespace

std::string SpotParser::DetectMode(double freqKhz, const std::string& comment) {
    // 2026-10-08 (user: clicking a station on LSB sometimes switched the receiver to CW). Two causes, both here:
    //  - the comment was searched for SUBSTRINGS, so an ordinary word containing "AM", "FM" or "CW" (TEAM, BEAMING, FMA ...) set a mode.
    //    Now the comment is split into words and only a whole word counts (a trailing number is allowed: CW599, PSK31).
    //  - with no mode in the comment, EVERYTHING below 10 MHz was called CW. Now only the CW/narrow-mode parts of the bands are CW; the
    //    rest of those bands is LSB (and 30 m, which has no phone, is CW).
    const std::string c = ToUpper(comment);
    std::vector<std::string> words;
    {
        std::string word;
        for (unsigned char ch : c) {
            if (std::isalnum(ch)) {
                word += static_cast<char>(ch);
            } else if (!word.empty()) {
                words.push_back(word);
                word.clear();
            }
        }
        if (!word.empty()) words.push_back(word);
    }
    // A whole word, optionally followed by digits only (CW, CW599, PSK31).
    const auto has = [&words](const std::string& key, bool allowDigits) {
        for (const auto& w : words) {
            if (w == key) return true;
            if (allowDigits && w.size() > key.size() && w.compare(0, key.size(), key) == 0 &&
                std::all_of(w.begin() + static_cast<std::ptrdiff_t>(key.size()), w.end(), [](unsigned char ch) { return std::isdigit(ch) != 0; })) {
                return true;
            }
        }
        return false;
    };

    std::optional<std::string> freqMode;
    if (NearAny(freqKhz, kFt8Freqs)) freqMode = "FT8";
    else if (NearAny(freqKhz, kFt4Freqs)) freqMode = "FT4";
    else if (NearAny(freqKhz, kWsprFreqs)) freqMode = "WSPR";
    else if (NearAny(freqKhz, kJt65Freqs)) freqMode = "JT65";

    if (has("FT8", false)) return "FT8";
    if (has("FT4", false)) return "FT4";
    if (has("RTTY", false)) return "RTTY";
    if (has("CW", true)) return "CW";
    if (has("USB", false)) return "USB";
    if (has("LSB", false)) return "LSB";
    if (has("SSB", false)) return freqKhz < 10000 ? "LSB" : "USB";
    if (has("AM", false)) return "AM";
    if (has("FM", false)) return "FM";
    if (has("WSPR", false)) return "WSPR";
    if (has("JT65", false)) return "JT65";
    if (has("JT9", false)) return "JT9";
    if (has("PSK", true)) return "PSK";
    if (has("DIGI", false)) return "DIGI";
    if (freqMode.has_value()) return *freqMode;

    if (freqKhz >= 26500 && freqKhz <= 27995) {
        bool ssbLike = c.find("SSB") != std::string::npos || freqKhz < 26965 || freqKhz > 27405;
        return ssbLike ? "USB" : "AM";
    }
    // Nothing in the comment and not a known digital frequency: guess from where in the band it is. The CW/narrow-mode parts are CW
    // (30 m has no phone at all); the rest of the bands below 10 MHz is LSB, above is USB.
    struct CwRange { double lowKhz; double highKhz; };
    constexpr std::array<CwRange, 4> kCwRanges = {{{1800.0, 1840.0}, {3500.0, 3570.0}, {7000.0, 7040.0}, {10100.0, 10150.0}}};
    for (const auto& range : kCwRanges) {
        if (freqKhz >= range.lowKhz && freqKhz <= range.highKhz) return "CW";
    }
    return freqKhz < 10000 ? "LSB" : "USB";
}

std::string SpotParser::FreqToBand(double khz) {
    for (const auto& range : kBandRanges) {
        if (khz >= range.lowKhz && khz <= range.highKhz) return range.band;
    }
    return "OTH";
}

std::string SpotParser::NormalizeTime(const std::string& raw) {
    std::string digits = std::regex_replace(raw, kTrailingZ, "");
    if (!std::regex_match(digits, kDigitsOnly)) return "";
    while (digits.size() < 4) digits = "0" + digits;
    return digits;
}

int SpotParser::AgeMinutes(const std::string& hhmm, std::chrono::system_clock::time_point now) {
    if (hhmm.size() != 4 || !std::all_of(hhmm.begin(), hhmm.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) return -1;
    const int hours = (hhmm[0] - '0') * 10 + (hhmm[1] - '0');
    const int minutes = (hhmm[2] - '0') * 10 + (hhmm[3] - '0');
    if (hours > 23 || minutes > 59) return -1;
    constexpr int kDay = 24 * 60;
    const auto nowMinutes = std::chrono::duration_cast<std::chrono::minutes>(now.time_since_epoch()).count();   // UTC
    const int age = (static_cast<int>(nowMinutes % kDay) - (hours * 60 + minutes) + kDay) % kDay;
    return age > kDay - 60 ? 0 : age;
}

namespace {
// A real spot line is well under 100 characters. The cluster servers are chosen by the user and can be anyone's, and std::regex backtracks
// deeply on a long line (the lazy (.*?) groups): MSVC's implementation throws regex_error or overflows the stack, which on the cluster's
// network thread would end the program. Long lines are not spots, so they are skipped before any regex runs.
constexpr size_t kMaxSpotLineChars = 300;

bool MatchSpot(const std::string& line, std::smatch& m, const std::regex& pattern) {
    try {
        return std::regex_match(line, m, pattern);
    } catch (const std::regex_error&) {
        return false;
    }
}
} // namespace

std::optional<Spot> SpotParser::TryParseLiveSpot(const std::string& rawLine) {
    if (rawLine.size() > kMaxSpotLineChars) return std::nullopt;
    std::string line = Clean(rawLine);
    if (line.empty()) return std::nullopt;

    std::smatch m;
    if (!MatchSpot(line, m, kLiveSpotPattern)) return std::nullopt;

    auto freq = TryParseInvariantDouble(m[2].str());
    if (!freq.has_value() || *freq < 100) return std::nullopt;

    std::string comment = Trim(m[4].str());
    Spot spot;
    spot.spotter = m[1].str();
    spot.freqKhz = *freq;
    spot.dx = ToUpper(m[3].str());
    spot.comment = comment;
    spot.mode = DetectMode(*freq, comment);
    spot.band = FreqToBand(*freq);
    spot.time = NormalizeTime(m[5].str());
    return spot;
}

std::optional<Spot> SpotParser::TryParseHistorySpot(const std::string& rawLine) {
    if (rawLine.size() > kMaxSpotLineChars) return std::nullopt;   // see TryParseLiveSpot
    std::string line = Clean(rawLine);
    if (line.empty()) return std::nullopt;

    std::smatch m;
    if (!MatchSpot(line, m, kHistorySpotPattern)) return std::nullopt;

    auto freq = TryParseInvariantDouble(m[1].str());
    if (!freq.has_value() || *freq < 100) return std::nullopt;

    std::string comment = Trim(m[4].str());
    Spot spot;
    spot.spotter = m[5].str();
    spot.freqKhz = *freq;
    spot.dx = ToUpper(m[2].str());
    spot.comment = comment;
    spot.mode = DetectMode(*freq, comment);
    spot.band = FreqToBand(*freq);
    spot.time = NormalizeTime(m[3].str());
    return spot;
}

} // namespace hl2::dxcluster
