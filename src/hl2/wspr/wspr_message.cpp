#include "hl2/wspr/wspr_message.hpp"

#include <array>
#include <cctype>
#include <cstdint>
#include <string>

namespace hl2::wspr {

namespace {

// Required protocol constant (G4JNT's own "The 37 allowed characters are
// allocated values from 0 to 36 such that '0'-'9' give 0-9, 'A' to 'Z'
// give 10 to 35 and [space] is given the value 36").
int CharValue(char c) {
    if (c == ' ') return 36;
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return -1;
}

char ValueChar(int v) {
    if (v == 36) return ' ';
    if (v >= 0 && v <= 9) return static_cast<char>('0' + v);
    return static_cast<char>('A' + (v - 10));
}

// Normalizes a bare callsign (up to 6 chars) into the fixed 6-character
// field G4JNT's own encoding expects: the call's single separating digit
// placed at index 2, achieved by prepending exactly one space when the
// digit is naturally at index 1 (a 1-character prefix, e.g. "G4JNT" ->
// " G4JNT") - the spec's own worked example - and left as-is when the
// digit is already at index 2 (a 2-character prefix, e.g. "GD4JNT"), then
// right-padded with spaces to 6 characters. Compound-prefix calls whose
// digit falls anywhere else (e.g. "4X1AB", where the prefix "4X" itself
// contains a digit) aren't representable by this encoding - G4JNT's own
// "Special Message Formats" need the separate two-transmission sequence,
// not built here.
std::optional<std::array<char, 6>> NormalizeCallsign(const std::string& call) {
    if (call.empty() || call.size() > 6) return std::nullopt;
    std::string upper;
    upper.reserve(call.size());
    for (char c : call) {
        if (!std::isalnum(static_cast<unsigned char>(c))) return std::nullopt;
        upper.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }

    int digitPos = -1;
    for (size_t i = 0; i < upper.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(upper[i]))) {
            digitPos = static_cast<int>(i);
            break;
        }
    }
    if (digitPos != 1 && digitPos != 2) return std::nullopt;
    const int frontPad = (digitPos == 1) ? 1 : 0;
    if (static_cast<int>(upper.size()) + frontPad > 6) return std::nullopt;

    std::array<char, 6> field{' ', ' ', ' ', ' ', ' ', ' '};
    for (size_t i = 0; i < upper.size(); ++i) field[static_cast<size_t>(frontPad) + i] = upper[i];
    return field;
}

std::optional<uint32_t> EncodeCallsign(const std::string& call) {
    const auto field = NormalizeCallsign(call);
    if (!field) return std::nullopt;
    const int v0 = CharValue((*field)[0]);
    const int v1 = CharValue((*field)[1]);
    const int v2 = CharValue((*field)[2]);
    const int v3 = CharValue((*field)[3]);
    const int v4 = CharValue((*field)[4]);
    const int v5 = CharValue((*field)[5]);
    // Position 2 (the second real character) can never be a space (G4JNT:
    // "the second character cannot then be a space"), position 3 (the
    // digit) must be 0-9, positions 4-6 (the suffix) must be letter-or-
    // space (never a digit - "characters at the end cannot be numbers").
    if (v0 < 0 || v1 < 0 || v1 == 36 || v2 < 0 || v2 > 9 || v3 < 10 || v4 < 10 || v5 < 10) return std::nullopt;

    uint32_t n = static_cast<uint32_t>(v0);
    n = n * 36 + static_cast<uint32_t>(v1);
    n = n * 10 + static_cast<uint32_t>(v2);
    n = n * 27 + static_cast<uint32_t>(v3 - 10);
    n = n * 27 + static_cast<uint32_t>(v4 - 10);
    n = n * 27 + static_cast<uint32_t>(v5 - 10);
    return n;
}

std::string DecodeCallsign(uint32_t n) {
    const int v5 = static_cast<int>(n % 27) + 10;
    n /= 27;
    const int v4 = static_cast<int>(n % 27) + 10;
    n /= 27;
    const int v3 = static_cast<int>(n % 27) + 10;
    n /= 27;
    const int v2 = static_cast<int>(n % 10);
    n /= 10;
    const int v1 = static_cast<int>(n % 36);
    n /= 36;
    const int v0 = static_cast<int>(n);

    std::string field;
    for (int v : {v0, v1, v2, v3, v4, v5}) field.push_back(ValueChar(v));
    const auto first = field.find_first_not_of(' ');
    const auto last = field.find_last_not_of(' ');
    if (first == std::string::npos) return {};
    return field.substr(first, last - first + 1);
}

std::optional<uint32_t> EncodeLocator(const std::string& locator) {
    if (locator.size() != 4) return std::nullopt;
    std::string upper;
    upper.reserve(4);
    for (char c : locator) upper.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    if (upper[0] < 'A' || upper[0] > 'R' || upper[1] < 'A' || upper[1] > 'R') return std::nullopt;
    if (!std::isdigit(static_cast<unsigned char>(upper[2])) || !std::isdigit(static_cast<unsigned char>(upper[3])))
        return std::nullopt;
    const int loc1 = upper[0] - 'A', loc2 = upper[1] - 'A', loc3 = upper[2] - '0', loc4 = upper[3] - '0';
    return static_cast<uint32_t>((179 - 10 * loc1 - loc3) * 180 + 10 * loc2 + loc4);
}

std::string DecodeLocator(uint32_t m1) {
    const int quotient = static_cast<int>(m1) / 180;
    const int rem = static_cast<int>(m1) % 180;
    const int loc2 = rem / 10, loc4 = rem % 10;
    const int x = 179 - quotient;
    const int loc1 = x / 10, loc3 = x % 10;
    std::string out(4, '?');
    out[0] = static_cast<char>('A' + loc1);
    out[1] = static_cast<char>('A' + loc2);
    out[2] = static_cast<char>('0' + loc3);
    out[3] = static_cast<char>('0' + loc4);
    return out;
}

} // namespace

std::optional<std::array<bool, 50>> PackWsprMessage(const WsprMessage& message) {
    const auto n = EncodeCallsign(message.callsign);
    const auto m1 = EncodeLocator(message.locator);
    if (!n || !m1) return std::nullopt;
    if (message.powerDbm < 0 || message.powerDbm > 60) return std::nullopt;
    // M = M1*128 + Pwr + 64 (G4JNT): the "+64" sets the power sub-field's
    // top bit, which this implementation's UnpackWsprMessage relies on to
    // recognize a standard message (vs. the special two-transmission
    // formats this module doesn't support).
    const uint32_t m = (*m1) * 128 + static_cast<uint32_t>(message.powerDbm) + 64;

    std::array<bool, 50> bits{};
    for (int i = 0; i < 28; ++i) bits[static_cast<size_t>(i)] = ((*n >> (27 - i)) & 1u) != 0;
    for (int i = 0; i < 22; ++i) bits[28 + static_cast<size_t>(i)] = ((m >> (21 - i)) & 1u) != 0;
    return bits;
}

std::optional<WsprMessage> UnpackWsprMessage(const std::array<bool, 50>& bits) {
    uint32_t n = 0;
    for (int i = 0; i < 28; ++i) n = (n << 1) | (bits[static_cast<size_t>(i)] ? 1u : 0u);
    uint32_t m = 0;
    for (int i = 0; i < 22; ++i) m = (m << 1) | (bits[28 + static_cast<size_t>(i)] ? 1u : 0u);

    const uint32_t m1 = m / 128;
    const int powerField = static_cast<int>(m % 128);
    const int dbm = powerField - 64;
    if (dbm < 0) return std::nullopt; // top bit clear: not a standard-format message
    // WSPR has no CRC, so a decode of noise can produce any 50 bits. A call field at or above 37*36*10*27*27*27 and a locator field at or above
    // 180*180 are not valid values (UnpackWsprAnyMessage below already refuses them); without this the decoders built garbage characters
    // ('[' and the like) into the callsign and locator.
    if (n >= 262177560u || m1 >= 32400u) return std::nullopt;

    WsprMessage out;
    out.callsign = DecodeCallsign(n);
    out.locator = DecodeLocator(m1);
    out.powerDbm = dbm;
    return out;
}

std::string FormatWsprMessage(const WsprMessage& message) {
    // Type 2 has no locator ("PJ4/K1ABC 37"); type 3 shows the call in angle brackets ("<K1ABC> EN50WC 33").
    std::string call = message.callsign;
    if (message.type == 3 && (call.empty() || call.front() != '<')) call = "<" + call + ">";
    std::string out = call;
    if (!message.locator.empty()) out += " " + message.locator;
    return out + " " + std::to_string(message.powerDbm);
}

// ---- All three message formats (2026-10-08) -------------------------------------------------------------------------------------
// Our own C++ built from G4JNT's "Special Message Formats" and the way WSJT-X's wsprd reads the formats (lib/wsprd, GNU GPL v3, see
// CREDITS.md): type 1 is a call, a 4-character locator and a power; type 2 a compound call with a prefix or suffix and a power; type 3 a
// 15-bit hash of the call with a 6-character locator and a power. The type is told apart by the 7-bit "power" part of the second field.

namespace {

constexpr uint32_t kCallFieldLimit = 262177560u; // 37 * 36 * 10 * 27 * 27 * 27: values at or above are not call fields

bool IsValidPowerValue(int dbm) {
    if (dbm < 0 || dbm > 60) return false;
    const int u = dbm % 10;
    return u == 0 || u == 3 || u == 7;
}

int NearestValidPower(int dbm) {
    constexpr int kAdjust[10] = {0, -1, 1, 0, -1, 2, 1, 0, -1, 1};
    if (dbm < 0) dbm = 0;
    if (dbm > 60) dbm = 60;
    return dbm + kAdjust[dbm % 10];
}

// A raw six-character call field with the digit in position 3, packed the way a call is. Spaces are allowed where a call would have
// them (a letter position can be blank). Used for the "call" slot of type 3, which holds the locator instead.
std::optional<uint32_t> PackRawField(const std::array<char, 6>& field) {
    int v[6];
    for (int i = 0; i < 6; ++i) v[i] = CharValue(field[static_cast<size_t>(i)]);
    if (v[0] < 0 || v[1] < 0 || v[1] == 36 || v[2] < 0 || v[2] > 9 || v[3] < 10 || v[4] < 10 || v[5] < 10) return std::nullopt;
    uint32_t n = static_cast<uint32_t>(v[0]);
    n = n * 36 + static_cast<uint32_t>(v[1]);
    n = n * 10 + static_cast<uint32_t>(v[2]);
    n = n * 27 + static_cast<uint32_t>(v[3] - 10);
    n = n * 27 + static_cast<uint32_t>(v[4] - 10);
    n = n * 27 + static_cast<uint32_t>(v[5] - 10);
    return n;
}

std::string RawFieldString(uint32_t n) {
    std::string s(6, ' ');
    s[5] = ValueChar(static_cast<int>(n % 27) + 10);
    n /= 27;
    s[4] = ValueChar(static_cast<int>(n % 27) + 10);
    n /= 27;
    s[3] = ValueChar(static_cast<int>(n % 27) + 10);
    n /= 27;
    s[2] = ValueChar(static_cast<int>(n % 10));
    n /= 10;
    s[1] = ValueChar(static_cast<int>(n % 36));
    n /= 36;
    s[0] = ValueChar(static_cast<int>(n));
    return s;
}

std::array<bool, 50> BitsFromFields(uint32_t n, uint32_t m) {
    std::array<bool, 50> bits{};
    for (int i = 0; i < 28; ++i) bits[static_cast<size_t>(i)] = ((n >> (27 - i)) & 1u) != 0;
    for (int i = 0; i < 22; ++i) bits[28 + static_cast<size_t>(i)] = ((m >> (21 - i)) & 1u) != 0;
    return bits;
}

std::string Upper(const std::string& s) {
    std::string out;
    for (char c : s) out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    return out;
}

// Splits a compound call into the standard call and the number the prefix/suffix field carries (what the receiver adds back).
// Prefix: 1-3 characters before the slash. Suffix: one letter or digit, or two digits (10-99), after it.
bool SplitCompoundCall(const std::string& compound, uint32_t& callField, uint32_t& prefixValue) {
    const auto slash = compound.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= compound.size()) return false;
    const std::string before = compound.substr(0, slash);
    const std::string after = compound.substr(slash + 1);
    auto isStandard = [](const std::string& c) { return EncodeCallsign(c).has_value(); };
    auto charValue = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c >= 'A' && c <= 'Z' ? c - 'A' + 10 : -1); };

    if (after.size() == 1 && isStandard(before)) {
        const int v = charValue(after[0]);
        if (v < 0) return false;
        callField = *EncodeCallsign(before);
        prefixValue = 60000u + static_cast<uint32_t>(v);
        return true;
    }
    if (after.size() == 2 && std::isdigit(static_cast<unsigned char>(after[0])) && std::isdigit(static_cast<unsigned char>(after[1])) &&
        after[0] != '0' && isStandard(before)) {
        callField = *EncodeCallsign(before);
        prefixValue = 60000u + 26u + static_cast<uint32_t>(10 * (after[0] - '0') + (after[1] - '0'));
        return true;
    }
    if (before.size() >= 1 && before.size() <= 3 && isStandard(after)) {
        uint32_t value = 0;
        std::string padded(3 - before.size(), ' ');
        padded += before;
        for (char c : padded) {
            const int v = c == ' ' ? 36 : charValue(c);
            if (v < 0) return false;
            value = value * 37 + static_cast<uint32_t>(v);
        }
        callField = *EncodeCallsign(after);
        prefixValue = value;
        return true;
    }
    return false;
}

std::optional<std::string> ApplyPrefixValue(uint32_t prefixValue, const std::string& call) {
    if (prefixValue < 60000u) {
        char pfx[3];
        uint32_t n = prefixValue;
        for (int i = 2; i >= 0; --i) {
            const uint32_t nc = n % 37;
            pfx[i] = nc <= 9 ? static_cast<char>('0' + nc) : (nc <= 35 ? static_cast<char>('A' + (nc - 10)) : ' ');
            n /= 37;
        }
        std::string prefix;
        for (char c : pfx) {
            if (c == ' ') prefix.clear(); else prefix.push_back(c);
        }
        return prefix + "/" + call;
    }
    const uint32_t nc = prefixValue - 60000u;
    if (nc <= 9) return call + "/" + static_cast<char>('0' + nc);
    if (nc <= 35) return call + "/" + static_cast<char>('A' + (nc - 10));
    if (nc <= 125) return call + "/" + static_cast<char>('0' + (nc - 26) / 10) + static_cast<char>('0' + (nc - 26) % 10);
    return std::nullopt;
}

} // namespace

bool IsValidWsprPower(int dbm) { return IsValidPowerValue(dbm); }

std::optional<std::array<bool, 50>> PackWsprAnyMessage(const WsprMessage& message) {
    if (message.type == 1) return PackWsprMessage(message);
    const std::string call = Upper(message.callsign);
    const int power = NearestValidPower(message.powerDbm);

    if (message.type == 2) {
        uint32_t callField = 0, prefixValue = 0;
        if (!SplitCompoundCall(call, callField, prefixValue)) return std::nullopt;
        const uint32_t nadd = prefixValue >= 32768u ? 1u : 0u;
        const uint32_t ng = prefixValue - 32768u * nadd;
        const uint32_t ntype = static_cast<uint32_t>(power) + 1u + nadd;
        const uint32_t m = 128u * ng + ntype + 64u;
        return BitsFromFields(callField, m);
    }
    if (message.type == 3) {
        if (call.empty() || call.size() > 12) return std::nullopt;
        std::string grid = Upper(message.locator);
        if (grid.size() != 4 && grid.size() != 6) return std::nullopt;
        if (grid[0] < 'A' || grid[0] > 'R' || grid[1] < 'A' || grid[1] > 'R' || !std::isdigit(static_cast<unsigned char>(grid[2])) ||
            !std::isdigit(static_cast<unsigned char>(grid[3]))) {
            return std::nullopt;
        }
        if (grid.size() == 6 && (grid[4] < 'A' || grid[4] > 'X' || grid[5] < 'A' || grid[5] > 'X')) return std::nullopt;
        grid.resize(6, ' ');
        // The locator travels in the call slot, rotated so its first letter ends up last: "EN50WC" -> "N50WCE".
        const std::array<char, 6> rotated = {grid[1], grid[2], grid[3], grid[4], grid[5], grid[0]};
        const auto n = PackRawField(rotated);
        if (!n) return std::nullopt;
        const uint32_t hash = WsprCallHash(call);
        const uint32_t m = 128u * hash + static_cast<uint32_t>(63 - power); // ntype = -(power+1); m = 128*hash + ntype + 64
        return BitsFromFields(*n, m);
    }
    return std::nullopt;
}

std::optional<WsprUnpacked> UnpackWsprAnyMessage(const std::array<bool, 50>& bits, WsprHashTable* hashes) {
    uint32_t n = 0;
    for (int i = 0; i < 28; ++i) n = (n << 1) | (bits[static_cast<size_t>(i)] ? 1u : 0u);
    uint32_t m = 0;
    for (int i = 0; i < 22; ++i) m = (m << 1) | (bits[28 + static_cast<size_t>(i)] ? 1u : 0u);

    if (n >= kCallFieldLimit) return std::nullopt;
    const uint32_t ngrid = m >> 7;
    if (ngrid >= 32400u) return std::nullopt; // not a locator (WSPR itself loses hashes this large, and so does every receiver)
    const int ntype = static_cast<int>(m & 127u) - 64;

    WsprUnpacked out;
    if (ntype >= 0 && ntype <= 62) {
        const int u = ntype % 10;
        if (u == 0 || u == 3 || u == 7) {
            out.message.type = 1;
            out.message.callsign = DecodeCallsign(n);
            out.message.locator = DecodeLocator(ngrid);
            out.message.powerDbm = ntype;
            if (hashes) hashes->Remember(out.message.callsign, out.message.locator);
            return out;
        }
        int nadd = u;
        if (u > 3) nadd = u - 3;
        if (u > 7) nadd = u - 7;
        const uint32_t prefixValue = ngrid + 32768u * static_cast<uint32_t>(nadd - 1);
        const auto call = ApplyPrefixValue(prefixValue, DecodeCallsign(n));
        if (!call) return std::nullopt;
        out.message.type = 2;
        out.message.callsign = *call;
        out.message.powerDbm = ntype - nadd;
        const int u2 = out.message.powerDbm % 10;
        out.plausible = (u2 == 0 || u2 == 3 || u2 == 7);
        if (out.plausible && hashes) hashes->Remember(out.message.callsign);
        return out;
    }
    if (ntype < 0) {
        out.message.type = 3;
        const int ndbm = -(ntype + 1);
        const std::string raw = RawFieldString(n);
        std::string grid;
        grid.push_back(raw[5]);
        grid.append(raw, 0, 5);
        while (!grid.empty() && grid.back() == ' ') grid.pop_back();
        out.message.locator = grid;
        out.message.powerDbm = ndbm;
        const int u = ndbm % 10;
        out.plausible = (u == 0 || u == 3 || u == 7) && grid.size() >= 4 && std::isalpha(static_cast<unsigned char>(grid[0])) &&
                        std::isalpha(static_cast<unsigned char>(grid[1])) && std::isdigit(static_cast<unsigned char>(grid[2])) &&
                        std::isdigit(static_cast<unsigned char>(grid[3]));
        const auto known = hashes ? hashes->Find(ngrid) : std::nullopt;
        out.message.callsign = known ? "<" + *known + ">" : "<...>";
        return out;
    }
    return std::nullopt;
}

} // namespace hl2::wspr
