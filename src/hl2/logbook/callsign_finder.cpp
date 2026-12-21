#include "hl2/logbook/callsign_finder.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <unordered_map>

#include "hl2/logbook/dxcc_lookup.hpp"

namespace hl2::logbook {

namespace {

// One character per spoken word. Letters use the NATO/ICAO alphabet (and the common spelling variants speech recognisers produce),
// digits use their English names.
const std::unordered_map<std::string, char>& PhoneticTable() {
    static const std::unordered_map<std::string, char> table = {
        {"ALPHA", 'A'},   {"ALFA", 'A'},    {"BRAVO", 'B'},   {"CHARLIE", 'C'}, {"DELTA", 'D'},   {"ECHO", 'E'},
        {"FOXTROT", 'F'}, {"GOLF", 'G'},    {"HOTEL", 'H'},   {"INDIA", 'I'},   {"JULIET", 'J'},  {"JULIETT", 'J'},
        {"KILO", 'K'},    {"LIMA", 'L'},    {"MIKE", 'M'},    {"NOVEMBER", 'N'}, {"OSCAR", 'O'},  {"PAPA", 'P'},
        {"QUEBEC", 'Q'},  {"ROMEO", 'R'},   {"SIERRA", 'S'},  {"TANGO", 'T'},  {"UNIFORM", 'U'}, {"VICTOR", 'V'},
        {"WHISKEY", 'W'}, {"WHISKY", 'W'},  {"XRAY", 'X'},    {"YANKEE", 'Y'},  {"ZULU", 'Z'},
        {"ZERO", '0'},    {"ONE", '1'},     {"TWO", '2'},     {"THREE", '3'},   {"FOUR", '4'},    {"FIVE", '5'},
        {"SIX", '6'},     {"SEVEN", '7'},   {"EIGHT", '8'},   {"NINE", '9'},    {"NINER", '9'},
    };
    return table;
}

std::string Upper(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

bool IsAlnum(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; }
bool IsDigit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }
bool IsAlpha(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }

// Splits into tokens of letters/digits (a token may end with "/P" style suffix, kept together). Punctuation separates tokens.
struct Token {
    std::string text;      // upper case
    bool afterBreak;       // a full stop, question mark or similar sentence break came before this token
};

std::vector<Token> Tokenize(std::string_view text) {
    std::vector<Token> tokens;
    std::string current;
    bool breakBefore = false;
    auto flush = [&] {
        if (!current.empty()) {
            tokens.push_back({Upper(current), breakBefore});
            current.clear();
            breakBefore = false;
        }
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (IsAlnum(c) || (c == '/' && !current.empty() && i + 1 < text.size() && IsAlnum(text[i + 1]))) {
            current.push_back(c);
        } else {
            flush();
            if (c == '.' || c == '?' || c == '!' || c == ';') breakBefore = true;
        }
    }
    flush();
    return tokens;
}

// Callsign shape: a 1-3 character prefix that ends in a digit-or-letter, ONE digit, then 1-3 letters (total 4-7 characters), with an
// optional portable suffix. The prefix table decides whether it is real.
bool CallsignShaped(const std::string& call) {
    std::string core = call;
    if (const auto slash = core.find('/'); slash != std::string::npos) core = core.substr(0, slash);
    if (core.size() < 4 || core.size() > 7) return false;
    // The last group of letters, preceded by a digit.
    std::size_t letters = 0;
    while (letters < core.size() && IsAlpha(core[core.size() - 1 - letters])) ++letters;
    if (letters < 1 || letters > 3) return false;
    if (core.size() <= letters) return false;
    if (!IsDigit(core[core.size() - 1 - letters])) return false;
    const std::size_t prefixLength = core.size() - letters - 1; // characters before the digit
    if (prefixLength < 1 || prefixLength > 3) return false;
    // A prefix of only digits ("123ABC") is not a callsign; band names like "40M" / "160M" are handled by the caller.
    bool prefixHasLetter = false;
    for (std::size_t i = 0; i < prefixLength; ++i) prefixHasLetter = prefixHasLetter || IsAlpha(core[i]);
    if (!prefixHasLetter && prefixLength > 1) return false;
    return true;
}

bool LooksLikeBandOrUnit(const std::string& token) {
    // 160M, 80M, 40M, 70CM, 10M ...  and things like 5G / 2M
    std::size_t i = 0;
    while (i < token.size() && IsDigit(token[i])) ++i;
    if (i == 0) return false;
    const std::string rest = token.substr(i);
    return rest == "M" || rest == "CM" || rest == "MM" || rest == "MHZ" || rest == "KHZ" || rest == "W" || rest == "KW" ||
           rest == "TH" || rest == "ST" || rest == "ND" || rest == "RD" || rest == "G";
}

bool KnownCallsign(const std::string& call) {
    return LookupCountry(call, std::nullopt).has_value();
}

void AddUnique(std::vector<std::string>& out, const std::string& call) {
    if (std::find(out.begin(), out.end(), call) == out.end()) out.push_back(call);
}

} // namespace

std::string DecodePhonetic(std::string_view text) {
    std::string out;
    for (const auto& token : Tokenize(text)) {
        const auto it = PhoneticTable().find(token.text);
        if (it != PhoneticTable().end()) {
            out.push_back(it->second);
        } else if (token.text.size() == 1 && IsAlnum(token.text[0])) {
            out.push_back(token.text[0]); // a bare letter or digit ("G 4 A B C")
        } else {
            break;
        }
    }
    return out;
}

std::vector<std::string> FindCallsigns(std::string_view text) {
    std::vector<std::string> found;
    const std::vector<Token> tokens = Tokenize(text);

    // 1. Written callsigns.
    for (const auto& token : tokens) {
        if (LooksLikeBandOrUnit(token.text)) continue;
        if (!CallsignShaped(token.text)) continue;
        // A word made only of letters, or only of digits, is never a callsign; shape already needs a digit and a letter.
        if (KnownCallsign(token.text)) AddUnique(found, token.text);
    }

    // 2. Phonetic callsigns: runs of words that each stand for one character.
    std::size_t i = 0;
    while (i < tokens.size()) {
        std::string run;
        std::size_t j = i;
        std::size_t phoneticWords = 0;
        while (j < tokens.size()) {
            if (j > i && tokens[j].afterBreak) break; // a sentence ended
            const auto it = PhoneticTable().find(tokens[j].text);
            if (it != PhoneticTable().end()) {
                run.push_back(it->second);
                ++phoneticWords;
            } else if (tokens[j].text.size() == 1 && IsAlnum(tokens[j].text[0]) && phoneticWords > 0) {
                run.push_back(tokens[j].text[0]); // a bare letter or digit continuing a phonetic run
            } else if (tokens[j].text.size() == 1 && IsAlnum(tokens[j].text[0]) && j + 1 < tokens.size() && PhoneticTable().count(tokens[j + 1].text)) {
                run.push_back(tokens[j].text[0]); // a bare letter or digit leading into one ("G four alpha ...")
            } else {
                break;
            }
            ++j;
        }
        if (phoneticWords >= 2 && run.size() >= 4) {
            // The run may be longer than the callsign (a name or a report may follow): take the longest valid callsign-shaped
            // stretch, preferring one that starts at the beginning.
            std::string best;
            for (std::size_t start = 0; start < run.size(); ++start) {
                for (std::size_t length = std::min<std::size_t>(7, run.size() - start); length >= 4; --length) {
                    const std::string candidate = run.substr(start, length);
                    if (CallsignShaped(candidate) && KnownCallsign(candidate)) {
                        if (candidate.size() > best.size()) best = candidate;
                        break;
                    }
                }
                if (!best.empty() && start == 0) break;
            }
            if (!best.empty()) AddUnique(found, best);
        }
        i = (j > i) ? j : i + 1;
    }
    return found;
}

} // namespace hl2::logbook
