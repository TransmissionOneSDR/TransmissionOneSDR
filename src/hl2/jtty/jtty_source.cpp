#include "hl2/jtty/jtty_source.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <string_view>

#include "hl2/ft8/ft8_message.hpp"

namespace hl2::jtty {

const char* const kControlPhrases[18] = {"AGN?",   "CALL?",    "AGN CALL", "NR?",  "AGN NR", "EXCH?",   "STATE?", "SECTION?", "ZONE?",
                                          "GRID?",  "RPRT?",    "QSL TU",   "TU",   "QRZ?",   "QSO B4",  "WAIT",   "NIL?",     "OK?"};

const char kTextAlphabet[65] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ +-./?!\"#$%,&*()_'=[]{}<>|:;";

namespace {

constexpr int kSectionCount = 86;

// The registered ARRL/RAC sections, in the order WSJT-X numbers them (1-86): the table behind the Field Day class + section exchange.
const char* const kSections[kSectionCount] = {
    "AB",  "AK",  "AL",  "AR",  "AZ",  "BC",  "CO",  "CT",  "DE",  "EB",  "EMA", "ENY", "EPA", "EWA", "GA",  "GH",  "IA",  "ID",  "IL",  "IN",
    "KS",  "KY",  "LA",  "LAX", "NS",  "MB",  "MDC", "ME",  "MI",  "MN",  "MO",  "MS",  "MT",  "NC",  "ND",  "NE",  "NFL", "NH",  "NL",  "NLI",
    "NM",  "NNJ", "NNY", "TER", "NTX", "NV",  "OH",  "OK",  "ONE", "ONN", "ONS", "OR",  "ORG", "PAC", "PR",  "QC",  "RI",  "SB",  "SC",  "SCV",
    "SD",  "SDG", "SF",  "SFL", "SJV", "SK",  "SNJ", "STX", "SV",  "TN",  "UT",  "VA",  "VI",  "VT",  "WCF", "WI",  "WMA", "WNY", "WPA", "WTX",
    "WV",  "WWA", "WY",  "DX",  "PE",  "NB"};

// 1-86, or 0 when `name` is not a registered section.
int SectionIndex(const std::string& name) {
    for (int i = 0; i < kSectionCount; ++i) {
        if (name == kSections[i]) return i + 1;
    }
    return 0;
}

int TextIndex(char c) {
    for (int i = 0; i < 64; ++i) {
        if (kTextAlphabet[i] == c) return i;
    }
    return -1;
}

int Base36Digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'Z') return 10 + (c - 'A');
    return -1;
}

// A two or three character base-36 token, most significant character first. A three-character token must not have a leading
// zero (it would have a shorter canonical spelling).
std::optional<uint32_t> PackToken(const std::string& token) {
    if (token.size() != 2 && token.size() != 3) return std::nullopt;
    uint32_t value = 0;
    for (char c : token) {
        const int digit = Base36Digit(c);
        if (digit < 0) return std::nullopt;
        value = value * 36 + static_cast<uint32_t>(digit);
    }
    if (token.size() == 3 && value < 36u * 36u) return std::nullopt;
    return value;
}

std::optional<std::string> UnpackToken(uint32_t value, int length) {
    uint32_t limit = 1;
    for (int i = 0; i < length; ++i) limit *= 36;
    if (value >= limit) return std::nullopt;
    if (length == 3 && value < 36u * 36u) return std::nullopt;
    std::string out(static_cast<size_t>(length), '0');
    for (int i = length - 1; i >= 0; --i) {
        const uint32_t digit = value % 36;
        out[static_cast<size_t>(i)] = static_cast<char>(digit < 10 ? '0' + digit : 'A' + (digit - 10));
        value /= 36;
    }
    return out;
}

std::optional<uint32_t> PackGrid4(const std::string& grid) {
    if (grid.size() != 4) return std::nullopt;
    const int f1 = grid[0] - 'A', f2 = grid[1] - 'A', d1 = grid[2] - '0', d2 = grid[3] - '0';
    if (f1 < 0 || f1 > 17 || f2 < 0 || f2 > 17 || d1 < 0 || d1 > 9 || d2 < 0 || d2 > 9) return std::nullopt;
    return static_cast<uint32_t>(((f1 * 18 + f2) * 10 + d1) * 10 + d2);
}

std::optional<std::string> UnpackGrid4(uint32_t index) {
    if (index >= 32400) return std::nullopt;
    std::string out(4, ' ');
    out[3] = static_cast<char>('0' + index % 10);
    index /= 10;
    out[2] = static_cast<char>('0' + index % 10);
    index /= 10;
    out[1] = static_cast<char>('A' + index % 18);
    out[0] = static_cast<char>('A' + index / 18);
    return out;
}

bool ValidNumber(int kind, int value) {
    if (kind < 0 || kind > 7 || value < 0 || value > 131071) return false;
    if (kind == kCqZone) return value >= 1 && value <= 40;
    if (kind == kItuZone) return value >= 1 && value <= 90;
    if (kind == kLicenseYear) return value <= 9999;
    return true;
}

std::string RenderNumber(int kind, int value) {
    char buf[32];
    switch (kind) {
        case kSerial: std::snprintf(buf, sizeof buf, value < 1000 ? "%03d" : "%d", value); break;
        case kCqZone:
        case kItuZone:
        case kCheck: std::snprintf(buf, sizeof buf, value < 100 ? "%02d" : "%d", value); break;
        case kLicenseYear: std::snprintf(buf, sizeof buf, "%04d", value); break;
        default: std::snprintf(buf, sizeof buf, "%d", value); break;
    }
    return buf;
}

std::string WithRole(int role, const std::string& field) { return role == 1 ? "599 " + field : field; }

// STRUCT30 word: 27-bit body, 3-bit family, then i2 = 2.
uint32_t FinishStruct(uint64_t body, int family) { return static_cast<uint32_t>(4 * (8 * body + static_cast<uint64_t>(family)) + 2); }

uint32_t Bits(uint64_t value, int firstBit, int width) { return static_cast<uint32_t>((value >> firstBit) & ((1ull << width) - 1ull)); }

} // namespace

std::optional<uint32_t> PackAtom(const Atom& atom) {
    switch (atom.kind) {
        case AtomKind::Call: {
            if (atom.subtype < 0 || atom.subtype > 5) return std::nullopt;
            const auto c28 = hl2::ft8::PackStandardCall28(atom.text);
            if (!c28) return std::nullopt;
            const int i2 = atom.subtype <= 3 ? 0 : 1;
            const int n2 = atom.subtype <= 3 ? atom.subtype : atom.subtype - 4;
            return (*c28 << 4) | (static_cast<uint32_t>(n2) << 2) | static_cast<uint32_t>(i2);
        }
        case AtomKind::ExchNum: {
            if ((atom.role != 0 && atom.role != 1) || !ValidNumber(atom.subtype, atom.value)) return std::nullopt;
            const uint64_t body = (static_cast<uint64_t>(atom.role) << 26) | (static_cast<uint64_t>(atom.subtype) << 22) |
                                  (static_cast<uint64_t>(atom.value) << 5);
            return FinishStruct(body, 0);
        }
        case AtomKind::ExchLoc: {
            if ((atom.role != 0 && atom.role != 1) || atom.subtype < 0 || atom.subtype > 4) return std::nullopt;
            const auto token = PackToken(atom.text);
            if (!token) return std::nullopt;
            const uint64_t body = (static_cast<uint64_t>(atom.role) << 26) | (static_cast<uint64_t>(atom.subtype) << 22) |
                                  (static_cast<uint64_t>(atom.text.size() - 2) << 21) | (static_cast<uint64_t>(*token) << 5);
            return FinishStruct(body, 1);
        }
        case AtomKind::ExchPair: {
            uint64_t pairData = 0;
            if (atom.subtype == kZoneLoc3) {
                if (atom.value < 1 || atom.value > 40) return std::nullopt;
                const auto token = PackToken(atom.text);
                if (!token) return std::nullopt;
                pairData = (static_cast<uint64_t>(atom.value) << 17) | (static_cast<uint64_t>(atom.text.size() - 2) << 16) | *token;
            } else if (atom.subtype == kClassSection) {
                if (atom.value < 1 || atom.value > 32 || atom.value2 < 1 || atom.value2 > kSectionCount) return std::nullopt;
                if (atom.text.size() != 1 || atom.text[0] < 'A' || atom.text[0] > 'F') return std::nullopt;
                pairData = (static_cast<uint64_t>(atom.value) << 17) | (static_cast<uint64_t>(atom.text[0] - 'A') << 14) |
                           (static_cast<uint64_t>(atom.value2) << 7);
            } else {
                return std::nullopt;
            }
            return FinishStruct((static_cast<uint64_t>(atom.subtype) << 24) | (pairData << 1), 2);
        }
        case AtomKind::ExchNumTime: {
            if ((atom.role != 0 && atom.role != 1) || atom.value < 0 || atom.value > 16383 || atom.value2 < 0 || atom.value2 > 1439) {
                return std::nullopt;
            }
            const uint64_t body = (static_cast<uint64_t>(atom.role) << 26) | (static_cast<uint64_t>(atom.value) << 12) |
                                  (static_cast<uint64_t>(atom.value2) << 1);
            return FinishStruct(body, 3);
        }
        case AtomKind::Control: {
            if (atom.subtype < 0 || atom.subtype > 17) return std::nullopt;
            return FinishStruct(static_cast<uint64_t>(atom.subtype) << 16, 4);
        }
        case AtomKind::Grid4: {
            if (atom.role != 0 && atom.role != 1) return std::nullopt;
            const auto index = PackGrid4(atom.text);
            if (!index) return std::nullopt;
            const uint64_t data = (static_cast<uint64_t>(atom.role) << 22) | (static_cast<uint64_t>(*index) << 7);
            return FinishStruct((1ull << 23) | data, 4);
        }
        case AtomKind::Text5: {
            std::string five = atom.text;
            if (five.size() > 5) return std::nullopt;
            five.resize(5, ' ');
            uint32_t top30 = 0;
            for (char c : five) {
                const int index = TextIndex(c);
                if (index < 0) return std::nullopt;
                top30 = top30 * 64 + static_cast<uint32_t>(index);
            }
            return top30 * 4 + 3;
        }
    }
    return std::nullopt;
}

std::optional<Atom> UnpackAtom(uint32_t word) {
    if (word == 0) return std::nullopt;
    const uint32_t i2 = word & 3u;
    const uint32_t top30 = word >> 2;
    Atom atom;
    if (i2 == 0 || i2 == 1) {
        const uint32_t n2 = top30 & 3u;
        if (i2 == 1 && n2 > 1) return std::nullopt;
        const auto call = hl2::ft8::UnpackStandardCall28(word >> 4);
        if (!call) return std::nullopt;
        // The call must also be one the sender could have packed (round trip, standard shape).
        const auto again = hl2::ft8::PackStandardCall28(*call);
        if (!again || *again != (word >> 4)) return std::nullopt;
        atom.kind = AtomKind::Call;
        atom.subtype = static_cast<int>(i2 == 0 ? n2 : n2 + 4);
        atom.text = *call;
        return atom;
    }
    if (i2 == 3) {
        atom.kind = AtomKind::Text5;
        atom.text.resize(5);
        for (int i = 0; i < 5; ++i) atom.text[static_cast<size_t>(i)] = kTextAlphabet[(top30 >> (6 * (4 - i))) & 63u];
        return atom;
    }
    // STRUCT30
    const uint32_t family = top30 & 7u;
    const uint64_t body = top30 >> 3;
    switch (family) {
        case 0: {
            atom.kind = AtomKind::ExchNum;
            atom.role = static_cast<int>(Bits(body, 26, 1));
            atom.subtype = static_cast<int>(Bits(body, 22, 4));
            atom.value = static_cast<int>(Bits(body, 5, 17));
            if (Bits(body, 0, 5) != 0 || !ValidNumber(atom.subtype, atom.value)) return std::nullopt;
            return atom;
        }
        case 1: {
            atom.kind = AtomKind::ExchLoc;
            atom.role = static_cast<int>(Bits(body, 26, 1));
            atom.subtype = static_cast<int>(Bits(body, 22, 4));
            const int length = static_cast<int>(Bits(body, 21, 1)) + 2;
            if (Bits(body, 0, 5) != 0 || atom.subtype > 4) return std::nullopt;
            const auto token = UnpackToken(Bits(body, 5, 16), length);
            if (!token) return std::nullopt;
            atom.text = *token;
            return atom;
        }
        case 2: {
            atom.kind = AtomKind::ExchPair;
            atom.subtype = static_cast<int>(Bits(body, 24, 3));
            const uint64_t pairData = Bits(body, 1, 23);
            if (Bits(body, 0, 1) != 0) return std::nullopt;
            if (atom.subtype == kZoneLoc3) {
                atom.value = static_cast<int>(Bits(pairData, 17, 6));
                const int length = static_cast<int>(Bits(pairData, 16, 1)) + 2;
                if (atom.value < 1 || atom.value > 40) return std::nullopt;
                const auto token = UnpackToken(Bits(pairData, 0, 16), length);
                if (!token) return std::nullopt;
                atom.text = *token;
            } else if (atom.subtype == kClassSection) {
                atom.value = static_cast<int>(Bits(pairData, 17, 6));
                const int classIndex = static_cast<int>(Bits(pairData, 14, 3));
                atom.value2 = static_cast<int>(Bits(pairData, 7, 7));
                if (atom.value < 1 || atom.value > 32 || classIndex > 5) return std::nullopt;
                if (atom.value2 < 1 || atom.value2 > kSectionCount || Bits(pairData, 0, 7) != 0) return std::nullopt;
                atom.text = std::string(1, static_cast<char>('A' + classIndex));
            } else {
                return std::nullopt;
            }
            return atom;
        }
        case 3: {
            atom.kind = AtomKind::ExchNumTime;
            atom.role = static_cast<int>(Bits(body, 26, 1));
            atom.value = static_cast<int>(Bits(body, 12, 14));
            atom.value2 = static_cast<int>(Bits(body, 1, 11));
            if (Bits(body, 0, 1) != 0 || atom.value2 > 1439) return std::nullopt;
            return atom;
        }
        case 4: {
            const uint32_t miscType = Bits(body, 23, 4);
            const uint64_t data = Bits(body, 0, 23);
            if (miscType == 0) {
                atom.kind = AtomKind::Control;
                atom.subtype = static_cast<int>(Bits(data, 16, 7));
                if (Bits(data, 0, 16) != 0 || atom.subtype > 17) return std::nullopt;
                return atom;
            }
            if (miscType == 1) {
                atom.kind = AtomKind::Grid4;
                atom.role = static_cast<int>(Bits(data, 22, 1));
                if (Bits(data, 0, 7) != 0) return std::nullopt;
                const auto grid = UnpackGrid4(Bits(data, 7, 15));
                if (!grid) return std::nullopt;
                atom.text = *grid;
                return atom;
            }
            return std::nullopt;
        }
        default: return std::nullopt;
    }
}

std::optional<std::string> RenderAtom(const Atom& atom) {
    switch (atom.kind) {
        case AtomKind::Call:
            switch (atom.subtype) {
                case kCq: return "CQ " + atom.text + " CQ";
                case kCall: return atom.text;
                case kTuCq: return "TU " + atom.text + " CQ";
                case kCallTu: return atom.text + " TU";
                case kCallAgn: return atom.text + " AGN?";
                case kTuNow: return "TU NOW " + atom.text;
                default: return std::nullopt;
            }
        case AtomKind::ExchNum:
            if ((atom.role != 0 && atom.role != 1) || !ValidNumber(atom.subtype, atom.value)) return std::nullopt;
            return WithRole(atom.role, RenderNumber(atom.subtype, atom.value));
        case AtomKind::ExchLoc:
            if ((atom.role != 0 && atom.role != 1) || atom.subtype < 0 || atom.subtype > 4) return std::nullopt;
            return WithRole(atom.role, atom.text);
        case AtomKind::ExchPair: {
            char buf[48];
            if (atom.subtype == kZoneLoc3) {
                std::snprintf(buf, sizeof buf, "599 %02d %s", atom.value, atom.text.c_str());
                return std::string(buf);
            }
            if (atom.subtype == kClassSection) {
                if (atom.value2 < 1 || atom.value2 > kSectionCount) return std::nullopt;
                std::snprintf(buf, sizeof buf, "%d%s %s", atom.value, atom.text.c_str(), kSections[atom.value2 - 1]);
                return std::string(buf);
            }
            return std::nullopt;
        }
        case AtomKind::ExchNumTime: {
            if ((atom.role != 0 && atom.role != 1) || atom.value < 0 || atom.value > 16383 || atom.value2 < 0 || atom.value2 > 1439) {
                return std::nullopt;
            }
            char buf[48];
            std::snprintf(buf, sizeof buf, "%s %02d%02d", RenderNumber(kSerial, atom.value).c_str(), atom.value2 / 60, atom.value2 % 60);
            return WithRole(atom.role, buf);
        }
        case AtomKind::Control:
            if (atom.subtype < 0 || atom.subtype > 17) return std::nullopt;
            return std::string(kControlPhrases[atom.subtype]);
        case AtomKind::Grid4: return WithRole(atom.role, atom.text);
        case AtomKind::Text5: {
            std::string five = atom.text;
            five.resize(5, ' ');
            return five;
        }
    }
    return std::nullopt;
}

Payload MakePayload(uint32_t word, bool endOfMessage) {
    Payload payload{};
    for (int i = 0; i < 32; ++i) payload[static_cast<size_t>(i)] = static_cast<uint8_t>((word >> (31 - i)) & 1u);
    payload[32] = 0;
    payload[33] = endOfMessage ? 1 : 0;
    return payload;
}

bool SplitPayload(const Payload& payload, uint32_t& word, bool& endOfMessage) {
    if (payload[32] != 0) return false;
    word = 0;
    for (int i = 0; i < 32; ++i) word = (word << 1) | (payload[static_cast<size_t>(i)] & 1u);
    endOfMessage = payload[33] != 0;
    return true;
}

namespace {

std::vector<std::string> SplitWords(const std::string& s) {
    std::vector<std::string> words;
    std::string current;
    for (char c : s) {
        if (c == ' ') {
            if (!current.empty()) words.push_back(current);
            current.clear();
        } else {
            current += c;
        }
    }
    if (!current.empty()) words.push_back(current);
    return words;
}

bool IsCanonicalDecimal(const std::string& s, int& value) {
    if (s.empty() || s.size() > 6) return false;
    if (s.size() > 1 && s[0] == '0') return false;
    long v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + (c - '0');
    }
    if (v > 131071) return false;
    value = static_cast<int>(v);
    return true;
}

// The structured atom (if any) that exactly one run of whole words stands for.
std::optional<Atom> AtomForWords(const std::vector<std::string>& w) {
    auto call = [](CallAction action, const std::string& text) -> std::optional<Atom> {
        if (!hl2::ft8::PackStandardCall28(text)) return std::nullopt;
        Atom a;
        a.kind = AtomKind::Call;
        a.subtype = action;
        a.text = text;
        return a;
    };
    if (w.size() == 3 && w[0] == "CQ" && w[2] == "CQ") return call(kCq, w[1]);
    if (w.size() == 3 && w[0] == "TU" && w[2] == "CQ") return call(kTuCq, w[1]);
    if (w.size() == 3 && w[0] == "TU" && w[1] == "NOW") return call(kTuNow, w[2]);
    if (w.size() == 2 && w[1] == "TU") return call(kCallTu, w[0]);
    if (w.size() == 2 && w[1] == "AGN?") return call(kCallAgn, w[0]);

    // Field Day: "<count><class> <section>", count 1-32 with no leading zero, class A-F, a registered section.
    if (w.size() == 2 && w[0].size() >= 2 && w[0].size() <= 3) {
        const char cls = w[0].back();
        int count = 0;
        const int section = SectionIndex(w[1]);
        if (cls >= 'A' && cls <= 'F' && section > 0 && IsCanonicalDecimal(w[0].substr(0, w[0].size() - 1), count) && count >= 1 && count <= 32) {
            Atom a;
            a.kind = AtomKind::ExchPair;
            a.subtype = kClassSection;
            a.value = count;
            a.value2 = section;
            a.text = std::string(1, cls);
            return a;
        }
    }

    std::string joined;
    for (size_t i = 0; i < w.size(); ++i) joined += (i ? " " : "") + w[i];
    for (int phrase = 0; phrase < 18; ++phrase) {
        if (joined == kControlPhrases[phrase]) {
            Atom a;
            a.kind = AtomKind::Control;
            a.subtype = phrase;
            return a;
        }
    }
    if (w.size() == 1) {
        if (auto a = call(kCall, w[0])) return a;
    }
    const bool full = w.size() == 2 && w[0] == "599";
    if (w.size() == 1 || full) {
        const std::string& field = w.back();
        int value = 0;
        if (IsCanonicalDecimal(field, value)) {
            Atom a;
            a.kind = AtomKind::ExchNum;
            a.subtype = kGenericNumber;
            a.role = full ? 1 : 0;
            a.value = value;
            return a;
        }
        if (PackGrid4(field)) {
            Atom a;
            a.kind = AtomKind::Grid4;
            a.role = full ? 1 : 0;
            a.text = field;
            return a;
        }
        if (full && PackToken(field) && std::any_of(field.begin(), field.end(), [](char c) { return c >= 'A' && c <= 'Z'; })) {
            Atom a;
            a.kind = AtomKind::ExchLoc;
            a.subtype = kGenericQth;
            a.role = 1;
            a.text = field;
            return a;
        }
    }
    return std::nullopt;
}

} // namespace

std::vector<Atom> PackText(const std::string& input) {
    // Normalise: upper case, no repeated or edge spaces, characters outside the alphabet become '#', at most 80 characters.
    std::string text;
    for (char raw : input.substr(0, 80)) {
        char c = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
        if (std::isspace(static_cast<unsigned char>(raw))) c = ' ';
        if (TextIndex(c) < 0) c = '#';
        if (c == ' ' && (text.empty() || text.back() == ' ')) continue;
        text += c;
    }
    while (!text.empty() && text.back() == ' ') text.pop_back();
    if (text.empty()) return {};

    const int n = static_cast<int>(text.size());
    struct Step {
        int frames = 1 << 20;
        int next = 0;
        bool structured = false;
        int consumed = 0;
        Atom atom;
    };
    std::vector<Step> best(static_cast<size_t>(n) + 1);
    best[static_cast<size_t>(n)].frames = 0;

    auto better = [](int frames, bool structured, int consumed, const Step& current) {
        if (frames != current.frames) return frames < current.frames;
        if (structured != current.structured) return structured;
        return consumed > current.consumed;
    };

    for (int i = n - 1; i >= 0; --i) {
        Step& here = best[static_cast<size_t>(i)];
        const bool tokenStart = text[static_cast<size_t>(i)] != ' ' && (i == 0 || text[static_cast<size_t>(i) - 1] == ' ');
        if (tokenStart) {
            // Spans of one to three whole words.
            for (int j = i; j <= n; ++j) {
                if (j != n && text[static_cast<size_t>(j)] != ' ') continue;
                if (j == i) continue;
                const auto words = SplitWords(text.substr(static_cast<size_t>(i), static_cast<size_t>(j - i)));
                if (words.size() > 3) break;
                const auto atom = AtomForWords(words);
                if (!atom) continue;
                const int next = j < n ? j + 1 : n; // the single space after the span is part of the atom
                const int frames = 1 + best[static_cast<size_t>(next)].frames;
                if (better(frames, true, next - i, here)) {
                    here.frames = frames;
                    here.next = next;
                    here.structured = true;
                    here.consumed = next - i;
                    here.atom = *atom;
                }
            }
        }
        // Five characters of free text (the last may be short; it is padded).
        const int take = std::min(5, n - i);
        const int frames = 1 + best[static_cast<size_t>(i + take)].frames;
        if (better(frames, false, take, here)) {
            here.frames = frames;
            here.next = i + take;
            here.structured = false;
            here.consumed = take;
            here.atom = Atom{};
            here.atom.kind = AtomKind::Text5;
            here.atom.text = text.substr(static_cast<size_t>(i), static_cast<size_t>(take));
        }
    }

    std::vector<Atom> atoms;
    for (int i = 0; i < n;) {
        const Step& step = best[static_cast<size_t>(i)];
        atoms.push_back(step.atom);
        i = step.next;
    }
    if (atoms.size() > 16) return {};
    return atoms;
}

std::vector<Payload> AtomsToPayloads(const std::vector<Atom>& atoms) {
    std::vector<Payload> out;
    for (size_t i = 0; i < atoms.size(); ++i) {
        const auto word = PackAtom(atoms[i]);
        if (!word) return {};
        out.push_back(MakePayload(*word, i + 1 == atoms.size()));
    }
    return out;
}

std::string ComposeMessageText(const std::vector<Atom>& atoms) {
    std::string text;
    for (const auto& atom : atoms) {
        const auto rendered = RenderAtom(atom);
        if (!rendered) continue;
        text += *rendered;
        if (atom.kind != AtomKind::Text5) text += ' ';
    }
    // The receiver keeps 80 characters of a message, filler included; a WSJT-X sender ends a message before that.
    if (text.size() > 80) text.resize(80);
    return StripFillerText(text);
}

std::string StripFillerText(const std::string& text) {
    constexpr std::string_view kFiller = "<<<<<";
    std::string out;
    bool separate = false;
    for (size_t i = 0; i < text.size();) {
        if (std::string_view(text).substr(i).starts_with(kFiller)) {
            separate = true;
            i += kFiller.size();
            continue;
        }
        const char c = text[i++];
        if (c == ' ' || (c >= '\t' && c <= '\r')) {
            separate = true;
            continue;
        }
        if (separate && !out.empty()) out += ' ';
        separate = false;
        out += c;
    }
    return out;
}

} // namespace hl2::jtty
