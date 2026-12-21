#include "hl2/translate/speech_recognizer.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <vector>

namespace hl2::translate {

namespace {
// Counts Unicode codepoints, not bytes - a UTF-8 continuation byte always
// has its top two bits as 10, so counting the non-continuation bytes
// counts characters regardless of script (1 byte for ASCII, 2-4 for
// Cyrillic/CJK/etc).
std::size_t Utf8Length(std::string_view s) {
    std::size_t n = 0;
    for (unsigned char c : s) {
        if ((c & 0xC0) != 0x80) ++n;
    }
    return n;
}

std::string Lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// Removes punctuation and spaces at both ends so "Thank you!" and " thank you. " compare equal.
std::string Core(std::string_view s) {
    std::string t = Lower(CleanCaptionText(s));
    auto isEdge = [](unsigned char c) { return std::isspace(c) || (c < 128 && std::ispunct(c)); };
    while (!t.empty() && isEdge(static_cast<unsigned char>(t.front()))) t.erase(t.begin());
    while (!t.empty() && isEdge(static_cast<unsigned char>(t.back()))) t.pop_back();
    return t;
}
} // namespace

std::string CleanCaptionText(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    bool pendingSpace = false;
    for (unsigned char c : text) {
        if (c < 0x20 || c == 0x7F || std::isspace(c)) {
            pendingSpace = !out.empty();
            continue;
        }
        if (pendingSpace) out.push_back(' ');
        pendingSpace = false;
        out.push_back(static_cast<char>(c));
    }
    return out;
}

bool IsLikelyHallucination(std::string_view text) {
    const std::string cleaned = CleanCaptionText(text);
    if (cleaned.empty()) return true;

    // A whole caption made of bracketed tags, such as "[BLANK_AUDIO]" or "(music)".
    {
        std::string t = cleaned;
        bool allTags = true;
        std::size_t i = 0;
        bool sawTag = false;
        while (i < t.size()) {
            const char c = t[i];
            if (c == ' ') { ++i; continue; }
            if (c == '[' || c == '(') {
                const char close = c == '[' ? ']' : ')';
                const auto end = t.find(close, i);
                if (end == std::string::npos) { allTags = false; break; }
                sawTag = true;
                i = end + 1;
            } else {
                allTags = false;
                break;
            }
        }
        if (allTags && sawTag) return true;
    }

    const std::string core = Core(cleaned);
    if (core.empty()) return true; // only punctuation or music notes

    static const std::array<const char*, 10> kStock = {
        "thank you",
        "thanks for watching",
        "thank you for watching",
        "thank you very much",
        "please subscribe",
        "subtitles by the amara.org community",
        "you",
        "the end",
        "music",
        "applause",
    };
    for (const char* stock : kStock) {
        if (core == stock) return true;
    }

    // The same short word repeated many times ("no no no no no no ...") is a decoding loop, not speech.
    std::size_t words = 0, sameAsFirst = 0;
    std::string first;
    std::size_t pos = 0;
    while (pos < core.size()) {
        auto space = core.find(' ', pos);
        if (space == std::string::npos) space = core.size();
        const std::string word = core.substr(pos, space - pos);
        if (!word.empty()) {
            if (words == 0) first = word;
            if (word == first) ++sameAsFirst;
            ++words;
        }
        pos = space + 1;
    }
    if (words >= 6 && sameAsFirst == words) return true;

    return false;
}

std::string TrimRepetition(std::string_view text) {
    struct Unit { std::string key; std::size_t end; };
    auto isAsciiPunct = [](unsigned char c) { return c < 128 && std::ispunct(c); };

    auto build = [&](bool byCodepoint) {
        std::vector<Unit> units;
        std::size_t i = 0;
        while (i < text.size()) {
            unsigned char c = static_cast<unsigned char>(text[i]);
            if (std::isspace(c) || isAsciiPunct(c)) { ++i; continue; }
            std::size_t j = i + 1;
            if (byCodepoint) {
                while (j < text.size() && (static_cast<unsigned char>(text[j]) & 0xC0) == 0x80) ++j; // rest of this code point
            } else {
                while (j < text.size() && !std::isspace(static_cast<unsigned char>(text[j]))) ++j;
            }
            std::string key;
            for (std::size_t k = i; k < j; ++k) {
                const unsigned char b = static_cast<unsigned char>(text[k]);
                if (isAsciiPunct(b)) continue;
                key.push_back(static_cast<char>(b < 128 ? std::tolower(b) : b));
            }
            if (!key.empty()) units.push_back({std::move(key), j});
            i = j;
        }
        return units;
    };

    std::vector<Unit> units = build(false);
    bool byCodepoint = false;
    if (units.size() < 4 && text.size() > 30) { // no spaces to speak of: Chinese, Japanese, ...
        units = build(true);
        byCodepoint = true;
    }
    const std::size_t maxBlock = byCodepoint ? 24 : 8;
    for (std::size_t start = 0; start < units.size(); ++start) {
        for (std::size_t n = 1; n <= maxBlock && start + n < units.size(); ++n) {
            // A short block must repeat more often before it counts as a loop.
            const std::size_t needed = byCodepoint ? (n < 4 ? 8 : 3) : (n == 1 ? 4 : 3);
            if (start + n * needed > units.size()) continue;
            bool repeats = true;
            for (std::size_t k = 0; k < n * (needed - 1) && repeats; ++k) repeats = units[start + k].key == units[start + k + n].key;
            if (repeats) {
                std::string kept = CleanCaptionText(text.substr(0, units[start + n - 1].end));
                while (!kept.empty() && (kept.back() == ',' || kept.back() == ';' || kept.back() == ':' || kept.back() == ' ')) kept.pop_back();
                return kept;
            }
        }
    }
    return std::string(text);
}

bool LooksInvented(std::string_view text, double audioSeconds, float confidence) {
    if (IsLikelyHallucination(text)) return true;
    if (confidence < 0.35f) return true;
    const std::string cleaned = CleanCaptionText(text);
    // Ordinary speech is about 12-18 characters a second; nobody says more than about 28. Counted as
    // Unicode characters, not UTF-8 bytes - Cyrillic/CJK/etc captions run 2-3 bytes per character, which
    // would otherwise push a perfectly normal non-Latin caption over this threshold on byte count alone.
    const std::size_t cleanedChars = Utf8Length(cleaned);
    if (audioSeconds > 0.0 && cleanedChars > 20 && static_cast<double>(cleanedChars) / audioSeconds > 28.0) return true;

    // A phrase that repeats itself: "we are going to we are going to we are going to".
    std::vector<std::string> words;
    {
        std::string current;
        for (unsigned char c : Lower(cleaned)) {
            if (std::isspace(c)) {
                if (!current.empty()) words.push_back(std::move(current));
                current.clear();
            } else if (!(c < 128 && std::ispunct(c))) {
                current.push_back(static_cast<char>(c));
            }
        }
        if (!current.empty()) words.push_back(std::move(current));
    }
    for (std::size_t n = 1; n <= 6; ++n) {
        const std::size_t needed = n == 1 ? 4 : 3; // one word four times running, or a longer phrase three times running
        if (words.size() < n * needed) continue;
        for (std::size_t start = 0; start + n * needed <= words.size(); ++start) {
            bool repeats = true;
            for (std::size_t k = 0; k < n * (needed - 1) && repeats; ++k) repeats = words[start + k] == words[start + k + n];
            if (repeats) return true;
        }
    }
    return false;
}

} // namespace hl2::translate
