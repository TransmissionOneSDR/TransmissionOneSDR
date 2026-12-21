#include "hl2/swl/eibi.hpp"

#include <charconv>
#include <cstdio>
#include <cstdlib>

namespace hl2::swl {

namespace {

std::vector<std::string_view> SplitSemicolons(std::string_view line) {
    std::vector<std::string_view> fields;
    size_t start = 0;
    while (true) {
        const size_t end = line.find(';', start);
        if (end == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}

std::string Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return std::string(s);
}

bool ParseInt(std::string_view s, int& out) {
    if (s.empty()) return false;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc() && ptr == s.data() + s.size();
}

bool ParseTimeRange(std::string_view s, int& startMinute, int& endMinute) {
    if (s.size() != 9 || s[4] != '-') return false;
    int a = 0, b = 0;
    if (!ParseInt(s.substr(0, 4), a) || !ParseInt(s.substr(5, 4), b)) return false;
    if (a / 100 > 24 || a % 100 > 59 || b / 100 > 24 || b % 100 > 59) return false;
    startMinute = (a / 100) * 60 + a % 100;
    endMinute = (b / 100) * 60 + b % 100;
    if (startMinute >= 1440) startMinute = 0;
    return true;
}

int DayIndex(std::string_view name) {
    static constexpr std::string_view kDays[] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
    for (int i = 0; i < 7; ++i) {
        if (name.substr(0, 2) == kDays[i]) return i;
    }
    return -1;
}

/// "1234567" (1 = Monday), "Sa", "Mo-Fr", "Sa,Su", or empty / anything unrecognised = every day.
uint8_t ParseDays(std::string_view s) {
    if (s.empty()) return 0x7F;
    uint8_t mask = 0;
    if (s.find_first_not_of("1234567") == std::string_view::npos) {
        for (char c : s) mask |= static_cast<uint8_t>(1u << (c - '1'));
        return mask;
    }
    size_t pos = 0;
    while (pos < s.size()) {
        size_t comma = s.find(',', pos);
        if (comma == std::string_view::npos) comma = s.size();
        const std::string_view part = s.substr(pos, comma - pos);
        const size_t dash = part.find('-');
        if (dash != std::string_view::npos) {
            const int from = DayIndex(part.substr(0, dash)), to = DayIndex(part.substr(dash + 1));
            if (from >= 0 && to >= 0) {
                for (int d = from;; d = (d + 1) % 7) {
                    mask |= static_cast<uint8_t>(1u << d);
                    if (d == to) break;
                }
            }
        } else if (const int d = DayIndex(part); d >= 0) {
            mask |= static_cast<uint8_t>(1u << d);
        }
        pos = comma + 1;
    }
    return mask == 0 ? uint8_t{0x7F} : mask; // notes such as "irr" must not hide the broadcast
}

int ParseMonthDay(std::string_view s) {
    int v = 0;
    if (s.size() != 4 || !ParseInt(s, v)) return 0;
    const int month = v / 100, day = v % 100;
    return (month >= 1 && month <= 12 && day >= 1 && day <= 31) ? v : 0;
}

/// Day of month of the last Sunday of March or October of `year` (both months have 31 days).
int LastSundayOfMonth(int year, int month) {
    const int y = month < 3 ? year - 1 : year;
    const int m = month < 3 ? month + 12 : month;
    const int h = (31 + (13 * (m + 1)) / 5 + y % 100 + (y % 100) / 4 + (y / 100) / 4 + 5 * (y / 100)) % 7; // 0 = Saturday
    const int weekdayMon0 = (h + 5) % 7;
    return 31 - ((weekdayMon0 + 1) % 7);
}

struct LanguageCode {
    std::string_view code;
    std::string_view name;
};

// EiBi language codes checked against the real schedule file (which broadcasters use each one); codes not listed show as themselves.
constexpr LanguageCode kLanguages[] = {
    {"A", "Arabic"},       {"E", "English"},     {"F", "French"},      {"S", "Spanish"},    {"R", "Russian"},
    {"P", "Portuguese"},   {"D", "German"},      {"I", "Italian"},     {"J", "Japanese"},   {"K", "Korean"},
    {"M", "Mandarin"},     {"C", "Chinese"},     {"T", "Thai"},        {"VN", "Vietnamese"}, {"IN", "Indonesian"},
    {"HI", "Hindi"},       {"UR", "Urdu"},       {"BE", "Bengali"},    {"TU", "Turkish"},   {"UK", "Ukrainian"},
    {"RO", "Romanian"},    {"PO", "Polish"},     {"CZ", "Czech"},      {"SK", "Slovak"},    {"SR", "Serbian"},
    {"HR", "Croatian"},    {"GR", "Greek"},      {"HU", "Hungarian"},  {"BU", "Bulgarian"}, {"FI", "Finnish"},
    {"NO", "Norwegian"},   {"DA", "Danish"},     {"SWE", "Swedish"},   {"NL", "Dutch"},     {"AH", "Amharic"},
    {"OO", "Oromo"},       {"TIG", "Tigrinya"},  {"SO", "Somali"},     {"SWA", "Swahili"},  {"HA", "Hausa"},
    {"FS", "Farsi"},       {"DR", "Dari"},       {"PS", "Pashto"},     {"KZ", "Kazakh"},    {"UI", "Uighur"},
    {"MO", "Mongolian"},   {"TB", "Tibetan"},    {"CA", "Cantonese"},  {"HK", "Hakka"},     {"BR", "Burmese"},
    {"KH", "Khmer"},       {"LAO", "Lao"},       {"NE", "Nepali"},     {"TAM", "Tamil"},    {"TEL", "Telugu"},
    {"TAG", "Tagalog"},    {"EO", "Esperanto"},  {"AZ", "Azeri"},      {"KU", "Kurdish"},   {"AL", "Albanian"},
    {"AR", "Armenian"},    {"TJ", "Tajik"},      {"SM", "Samoan"},     {"TO", "Tongan"},    {"CR", "Creole"},
    {"FU", "Fulani"},      {"BM", "Bambara"},    {"KG", "Kyrgyz"},     {"Q", "Quechua"},
    {"-CW", "Morse code"}, {"-TS", "Time signal"}, {"-TY", "Teletype"}, {"-MX", "Music"},
};

} // namespace

std::string LanguageName(std::string_view code) {
    std::string out;
    size_t pos = 0;
    while (pos <= code.size()) {
        size_t comma = code.find(',', pos);
        if (comma == std::string_view::npos) comma = code.size();
        const std::string_view part = code.substr(pos, comma - pos);
        std::string name(part);
        for (const auto& l : kLanguages) {
            if (l.code == part) {
                name = std::string(l.name);
                break;
            }
        }
        if (!out.empty()) out += ", ";
        out += name;
        pos = comma + 1;
    }
    return out;
}

std::vector<EibiEntry> ParseEibiCsv(std::string_view text) {
    std::vector<EibiEntry> out;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string_view::npos) eol = text.size();
        const std::string_view line = text.substr(pos, eol - pos);
        pos = eol + 1;

        const auto fields = SplitSemicolons(line);
        if (fields.size() < 7) continue;
        EibiEntry e;
        const std::string khzText = Trim(fields[0]);
        char* endPtr = nullptr;
        e.khz = std::strtod(khzText.c_str(), &endPtr);
        if (khzText.empty() || *endPtr != '\0' || !(e.khz >= 100.0 && e.khz <= 30000.0)) continue;   // (written so a NaN such as "nan" is rejected too)
        if (!ParseTimeRange(Trim(fields[1]), e.startMinute, e.endMinute)) continue;
        e.dayMask = ParseDays(Trim(fields[2]));
        e.country = Trim(fields[3]);
        e.station = Trim(fields[4]);
        e.language = Trim(fields[5]);
        e.target = Trim(fields[6]);
        if (fields.size() > 10) {
            e.seasonStart = ParseMonthDay(Trim(fields[9]));
            e.seasonStop = ParseMonthDay(Trim(fields[10]));
        }
        if (e.station.empty()) continue;
        out.push_back(std::move(e));
    }
    return out;
}

bool IsOnAir(const EibiEntry& entry, int weekdayMonday0, int month, int day, int minuteOfDay) {
    if (entry.seasonStart != 0 && entry.seasonStop != 0) {
        const int today = month * 100 + day;
        const bool inside = entry.seasonStart <= entry.seasonStop ? (today >= entry.seasonStart && today <= entry.seasonStop)
                                                                  : (today >= entry.seasonStart || today <= entry.seasonStop);
        if (!inside) return false;
    }
    const bool overnight = entry.endMinute <= entry.startMinute;
    int scheduleDay = weekdayMonday0;
    bool timeOk;
    if (!overnight) {
        timeOk = minuteOfDay >= entry.startMinute && minuteOfDay < entry.endMinute;
    } else if (minuteOfDay >= entry.startMinute) {
        timeOk = true;
    } else {
        // After midnight an overnight broadcast still belongs to the previous day's schedule line.
        timeOk = minuteOfDay < entry.endMinute;
        scheduleDay = (weekdayMonday0 + 6) % 7;
    }
    return timeOk && (entry.dayMask & (1u << scheduleDay)) != 0;
}

std::string EibiSeasonFileName(int year, int month, int day) {
    const int summerStart = 300 + LastSundayOfMonth(year, 3);
    const int summerEnd = 1000 + LastSundayOfMonth(year, 10);
    const int today = month * 100 + day;
    char buf[32];
    if (today >= summerStart && today < summerEnd) {
        std::snprintf(buf, sizeof buf, "sked-a%02d.csv", year % 100);
    } else {
        const int startYear = today >= summerEnd ? year : year - 1; // January to March belongs to the winter season begun last year
        std::snprintf(buf, sizeof buf, "sked-b%02d.csv", startYear % 100);
    }
    return buf;
}

} // namespace hl2::swl
