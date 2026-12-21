#include "hl2/ft8/ft8_message.hpp"

#include <array>
#include <cctype>
#include <cstdio>
#include <deque>
#include <mutex>

namespace hl2::ft8 {

namespace {

// Required protocol constants (FT4/FT8 QEX paper Table 7 and Appendix A).
// Character tables for the 28-bit standard-callsign encoding: position 1
// of the 6-char field may be blank or a digit/letter (37 values); position
// 2 is always a digit/letter, never blank (36 values, this is the required
// alphabet - every standard call has at least a 1-character prefix so this
// slot is always filled); position 3 is always the call's single decimal
// digit (10 values); positions 4-6 (the suffix) may each be blank or a
// letter (27 values).
constexpr const char* kA1 = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr const char* kA2 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr const char* kA3 = "0123456789";
constexpr const char* kA4 = " ABCDEFGHIJKLMNOPQRSTUVWXYZ";

constexpr uint32_t kTokenDe = 0;
constexpr uint32_t kTokenQrz = 1;
constexpr uint32_t kTokenCq = 2;
// Required base offsets (QEX paper Table 7): the 22-bit hash-code range
// starts at 2,063,592 and the standard-callsign range starts right after
// the hash range ends, at 2,063,592 + 4,194,304 = 6,257,896. The paper's
// own printed table cell for the standard-callsign row reads "6257896 +
// (0 to 268435455)", which is really (c28_base + max_c28), not (base +
// max_offset): 268,435,455 is 2^28-1, the largest value a 28-bit field can
// hold at all, not an offset on top of the base - adding both as the table
// text reads literally would overflow past 2^28. The actual offset range
// is 0 to 262,177,559 (262,177,560 values - exactly the paper's own count
// of possible standard call signs, 37x36x10x27x27x27), which lands the
// maximum c28 exactly on 2^28-1 as it must.
constexpr uint32_t kHashBase = 2063592;
constexpr uint32_t kStandardCallBase = 6257896;

constexpr int FindIndex(const char* alphabet, char ch) {
    for (int i = 0; alphabet[i] != '\0'; ++i) {
        if (alphabet[i] == ch) return i;
    }
    return -1;
}

// Packs a bare standard callsign (no "/R" or "/P", already upper-cased) into
// its 28-bit c28 offset-from-base value, or std::nullopt if it isn't a
// valid standard call.
//
// Padding convention (derived by hand-tracing std_call_to_c28.f90's
// arithmetic, NOT a literal port of it - see this file's own derivation
// note below): the call's prefix (1-2 chars) is right-justified in a fixed
// 2-character zone, its single separating digit sits fixed at position 3,
// and its suffix (1-3 letters) is left-justified in a fixed 3-character
// zone. Right-justifying the WHOLE concatenated call string (what the
// reference program literally does) only happens to equal this for calls
// whose prefix is exactly 1 char AND suffix is exactly 3 chars (there's no
// slack to misplace) or for exactly-6-character calls (no slack at all);
// for a call like "W1AW" or "K9AN" (a 2-letter suffix, so 4 characters
// total) it misplaces the digit and lands outside the standard-callsign
// value range entirely, colliding with the hash-code range - caught by
// self-consistency: the per-field sub-index must never go negative, and it
// does under the naive whole-string reading for exactly these short calls.
std::optional<uint32_t> EncodeStandardCallOffset(const std::string& call) {
    if (call.size() < 3 || call.size() > 6) return std::nullopt;
    int digitPos = -1;
    for (int i = static_cast<int>(call.size()) - 1; i >= 0; --i) {
        if (std::isdigit(static_cast<unsigned char>(call[i]))) { digitPos = i; break; }
    }
    if (digitPos < 0) return std::nullopt;
    const std::string prefix = call.substr(0, static_cast<size_t>(digitPos));
    const char digit = call[static_cast<size_t>(digitPos)];
    const std::string suffix = call.substr(static_cast<size_t>(digitPos) + 1);
    if (prefix.empty() || prefix.size() > 2 || suffix.empty() || suffix.size() > 3) return std::nullopt;
    bool prefixHasLetter = false;
    for (char c : prefix) {
        if (std::isupper(static_cast<unsigned char>(c))) prefixHasLetter = true;
        else if (!std::isdigit(static_cast<unsigned char>(c))) return std::nullopt;
    }
    if (!prefixHasLetter) return std::nullopt;
    for (char c : suffix) {
        if (!std::isupper(static_cast<unsigned char>(c))) return std::nullopt;
    }

    std::array<char, 6> field{' ', ' ', ' ', ' ', ' ', ' '};
    for (size_t i = 0; i < prefix.size(); ++i) field[2 - prefix.size() + i] = prefix[i];
    field[2] = digit;
    for (size_t i = 0; i < suffix.size(); ++i) field[3 + i] = suffix[i];

    const int i1 = FindIndex(kA1, field[0]);
    const int i2 = FindIndex(kA2, field[1]);
    const int i3 = FindIndex(kA3, field[2]);
    const int i4 = FindIndex(kA4, field[3]);
    const int i5 = FindIndex(kA4, field[4]);
    const int i6 = FindIndex(kA4, field[5]);
    if (i1 < 0 || i2 < 0 || i3 < 0 || i4 < 0 || i5 < 0 || i6 < 0) return std::nullopt;

    return static_cast<uint32_t>(36 * 10 * 27 * 27 * 27 * i1 + 10 * 27 * 27 * 27 * i2 +
                                  27 * 27 * 27 * i3 + 27 * 27 * i4 + 27 * i5 + i6);
}

std::string DecodeStandardCallOffset(uint32_t offset) {
    const int i1 = static_cast<int>(offset / (36u * 10 * 27 * 27 * 27));
    offset %= 36u * 10 * 27 * 27 * 27;
    const int i2 = static_cast<int>(offset / (10u * 27 * 27 * 27));
    offset %= 10u * 27 * 27 * 27;
    const int i3 = static_cast<int>(offset / (27u * 27 * 27));
    offset %= 27u * 27 * 27;
    const int i4 = static_cast<int>(offset / (27u * 27));
    offset %= 27u * 27;
    const int i5 = static_cast<int>(offset / 27u);
    const int i6 = static_cast<int>(offset % 27u);

    const char c0 = kA1[i1];
    const char c1 = kA2[i2];
    const char c2 = kA3[i3];
    const char c3 = kA4[i4];
    const char c4 = kA4[i5];
    const char c5 = kA4[i6];

    std::string prefix = (c0 == ' ') ? std::string(1, c1) : std::string({c0, c1});
    std::string suffix;
    for (char c : {c3, c4, c5}) if (c != ' ') suffix.push_back(c);
    return prefix + c2 + suffix;
}

// ---- long (non-standard) call signs ----
constexpr const char* kA38 = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ/";
constexpr size_t kLongCall = 11;

bool IsLongCall(const std::string& call) {
    if (call.size() < 3 || call.size() > kLongCall || EncodeStandardCallOffset(call)) return false;
    if (call.ends_with("/R") || call.ends_with("/P")) return false;
    bool letter = false, digit = false;
    for (char c : call) {
        if (c >= 'A' && c <= 'Z') letter = true;
        else if (c >= '0' && c <= '9') digit = true;
        else if (c != '/') return false;
    }
    return letter && digit;
}

uint64_t Base38(const std::string& text) {
    uint64_t n = 0;
    for (char c : text) n = n * 38 + static_cast<uint64_t>(FindIndex(kA38, c));
    return n;
}

// The protocol's call-sign hash: the top `bits` bits of a fixed multiple of the call, padded on the right to 11 characters.
uint32_t CallHash(std::string call, int bits) {
    call.resize(kLongCall, ' ');
    return static_cast<uint32_t>((47055833459ULL * Base38(call)) >> (64 - bits));
}

std::mutex gCallsMutex;
std::deque<std::string> gCalls; // newest first

std::string CallForHash(uint32_t hash, int bits) {
    const std::scoped_lock lock(gCallsMutex);
    for (const auto& call : gCalls) {
        if (CallHash(call, bits) == hash) return call;
    }
    return "<...>";
}

std::optional<uint32_t> EncodeC28(const std::string& token);

std::optional<uint32_t> EncodeC28OrHash(const std::string& token) {
    if (IsLongCall(token)) return kHashBase + CallHash(token, 22);
    return EncodeC28(token);
}

std::optional<uint32_t> EncodeC28(const std::string& token) {
    if (token.empty() || token.find('/') != std::string::npos) return std::nullopt;
    if (token == "DE") return kTokenDe;
    if (token == "QRZ") return kTokenQrz;
    if (token == "CQ") return kTokenCq;
    return EncodeStandardCallOffset(token).transform(
        [](uint32_t offset) { return kStandardCallBase + offset; });
}

std::optional<std::string> DecodeC28(uint32_t c28) {
    if (c28 == kTokenDe) return "DE";
    if (c28 == kTokenQrz) return "QRZ";
    if (c28 == kTokenCq) return "CQ";
    if (c28 >= kStandardCallBase) return DecodeStandardCallOffset(c28 - kStandardCallBase);
    if (c28 >= kHashBase) return CallForHash(c28 - kHashBase, 22);
    // CQ-with-modifier (3 to 532443) is a real, spec-defined value but not yet implemented here.
    return std::nullopt;
}

// g15: a 4-character Maidenhead grid, a signal report, or one of
// RRR/RR73/73/blank (grid4_to_g15.f90's own algorithm - see this header's
// remarks; this part matched the reference program's literal behavior with
// no correction needed, unlike the callsign padding above).
constexpr int kMaxGrid4 = 32400;

bool IsGrid4(const std::string& s) {
    return s.size() == 4 && s[0] >= 'A' && s[0] <= 'R' && s[1] >= 'A' && s[1] <= 'R' &&
           std::isdigit(static_cast<unsigned char>(s[2])) && std::isdigit(static_cast<unsigned char>(s[3]));
}

std::optional<uint16_t> EncodeG15(const std::string& s) {
    if (IsGrid4(s) && s != "RR73") {
        const int j1 = (s[0] - 'A') * 18 * 10 * 10;
        const int j2 = (s[1] - 'A') * 10 * 10;
        const int j3 = (s[2] - '0') * 10;
        const int j4 = (s[3] - '0');
        return static_cast<uint16_t>(j1 + j2 + j3 + j4);
    }
    if (s.empty()) return static_cast<uint16_t>(kMaxGrid4 + 1);
    if (s == "RRR") return static_cast<uint16_t>(kMaxGrid4 + 2);
    if (s == "RR73") return static_cast<uint16_t>(kMaxGrid4 + 3);
    if (s == "73") return static_cast<uint16_t>(kMaxGrid4 + 4);
    if (s[0] == '+' || s[0] == '-') {
        for (size_t i = 1; i < s.size(); ++i) if (!std::isdigit(static_cast<unsigned char>(s[i]))) return std::nullopt;
        if (s.size() < 2 || s.size() > 3) return std::nullopt;
        const int report = std::atoi(s.c_str());
        if (report < -30 || report > 99) return std::nullopt;
        return static_cast<uint16_t>(kMaxGrid4 + report + 35);
    }
    return std::nullopt;
}

std::optional<std::string> DecodeG15(uint16_t v) {
    if (v < kMaxGrid4) {
        const int j1 = v / (18 * 10 * 10);
        const int j2 = (v / (10 * 10)) % 18;
        const int j3 = (v / 10) % 10;
        const int j4 = v % 10;
        return std::string({static_cast<char>('A' + j1), static_cast<char>('A' + j2),
                             static_cast<char>('0' + j3), static_cast<char>('0' + j4)});
    }
    const int off = v - kMaxGrid4;
    if (off == 1) return std::string();
    if (off == 2) return std::string("RRR");
    if (off == 3) return std::string("RR73");
    if (off == 4) return std::string("73");
    const int report = off - 35;
    if (report < -30 || report > 99) return std::nullopt;
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%+03d", report);
    return std::string(buf);
}

template <size_t N>
void WriteBitsMsbFirst(std::array<bool, N>& bits, size_t start, uint32_t value, int width) {
    for (int i = 0; i < width; ++i) bits[start + static_cast<size_t>(i)] = ((value >> (width - 1 - i)) & 1u) != 0;
}

template <size_t N>
uint32_t ReadBitsMsbFirst(const std::array<bool, N>& bits, size_t start, int width) {
    uint32_t v = 0;
    for (int i = 0; i < width; ++i) v = (v << 1) | (bits[start + static_cast<size_t>(i)] ? 1u : 0u);
    return v;
}

std::optional<std::array<bool, 77>> PackLongCallMessage(const StandardMessageFields& f) {
    if (f.call1SlashR || f.call2SlashR || f.ackR) return std::nullopt;
    int word = 0;
    if (f.gridOrReport == "RRR") word = 1;
    else if (f.gridOrReport == "RR73") word = 2;
    else if (f.gridOrReport == "73") word = 3;
    else if (!f.gridOrReport.empty() && !IsGrid4(f.gridOrReport)) return std::nullopt;

    const bool cq = f.call1 == "CQ";
    // The sender's call goes in full when it is a long one; otherwise the long call is the other station's.
    const bool firstInFull = !cq && !IsLongCall(f.call2);
    const std::string& full = firstInFull ? f.call1 : f.call2;
    const std::string& hashed = firstInFull ? f.call2 : f.call1;
    if (!IsLongCall(full)) return std::nullopt;
    if (!cq && !IsLongCall(hashed) && !EncodeStandardCallOffset(hashed)) return std::nullopt;

    std::array<bool, 77> bits{};
    WriteBitsMsbFirst(bits, 0, cq ? 0u : CallHash(hashed, 12), 12);
    const uint64_t n58 = Base38(full);
    WriteBitsMsbFirst(bits, 12, static_cast<uint32_t>(n58 >> 32), 26);
    WriteBitsMsbFirst(bits, 38, static_cast<uint32_t>(n58), 32);
    bits[70] = firstInFull;
    WriteBitsMsbFirst(bits, 71, static_cast<uint32_t>(cq ? 0 : word), 2);
    bits[73] = cq;
    WriteBitsMsbFirst(bits, 74, 4u, 3); // i3 = 4
    return bits;
}

std::optional<StandardMessageFields> UnpackLongCallMessage(const std::array<bool, 77>& bits) {
    uint64_t n58 = (static_cast<uint64_t>(ReadBitsMsbFirst(bits, 12, 26)) << 32) | ReadBitsMsbFirst(bits, 38, 32);
    std::string full;
    for (size_t i = 0; i < kLongCall; ++i, n58 /= 38) {
        const char c = kA38[n58 % 38];
        if (c != ' ') full.insert(full.begin(), c);
    }
    if (full.size() < 3) return std::nullopt;
    RememberCall(full);

    StandardMessageFields out;
    if (bits[73]) {
        out.call1 = "CQ";
        out.call2 = full;
        return out;
    }
    const std::string other = CallForHash(ReadBitsMsbFirst(bits, 0, 12), 12);
    out.call1 = bits[70] ? full : other;
    out.call2 = bits[70] ? other : full;
    static const char* const kWords[] = {"", "RRR", "RR73", "73"};
    out.gridOrReport = kWords[ReadBitsMsbFirst(bits, 71, 2)];
    return out;
}

} // namespace

void RememberCall(const std::string& call) {
    if (!IsLongCall(call) && !EncodeStandardCallOffset(call)) return;
    const std::scoped_lock lock(gCallsMutex);
    std::erase(gCalls, call);
    gCalls.push_front(call);
    if (gCalls.size() > 2000) gCalls.pop_back();
}

bool CallAllowedOn(const std::string& call, double dialHz) {
    if (dialHz >= 26'500'000.0 && dialHz <= 27'999'000.0) return true;
    return call == "CQ" || call == "DE" || call == "QRZ" || call.find('/') != std::string::npos ||
           EncodeStandardCallOffset(call).has_value();
}

std::optional<std::array<bool, 77>> PackStandardMessage(const StandardMessageFields& fields) {
    RememberCall(fields.call1);
    RememberCall(fields.call2);
    const bool longCall = IsLongCall(fields.call1) || IsLongCall(fields.call2);
    const bool hasReport = !fields.gridOrReport.empty() && (fields.gridOrReport[0] == '+' || fields.gridOrReport[0] == '-');
    if (longCall && !hasReport) return PackLongCallMessage(fields);

    const auto c28_1 = EncodeC28OrHash(fields.call1);
    const auto c28_2 = EncodeC28OrHash(fields.call2);
    const auto g15 = EncodeG15(fields.gridOrReport);
    if (!c28_1 || !c28_2 || !g15) return std::nullopt;

    std::array<bool, 77> bits{};
    WriteBitsMsbFirst(bits, 0, *c28_1, 28);
    bits[28] = fields.call1SlashR;
    WriteBitsMsbFirst(bits, 29, *c28_2, 28);
    bits[57] = fields.call2SlashR;
    bits[58] = fields.ackR;
    WriteBitsMsbFirst(bits, 59, *g15, 15);
    WriteBitsMsbFirst(bits, 74, 1u, 3); // i3 = 1
    return bits;
}

std::optional<StandardMessageFields> UnpackStandardMessage(const std::array<bool, 77>& bits) {
    if (ReadBitsMsbFirst(bits, 74, 3) == 4) return UnpackLongCallMessage(bits);
    if (ReadBitsMsbFirst(bits, 74, 3) != 1) return std::nullopt;

    auto call1 = DecodeC28(ReadBitsMsbFirst(bits, 0, 28));
    auto call2 = DecodeC28(ReadBitsMsbFirst(bits, 29, 28));
    auto gridOrReport = DecodeG15(static_cast<uint16_t>(ReadBitsMsbFirst(bits, 59, 15)));
    if (!call1 || !call2 || !gridOrReport) return std::nullopt;

    RememberCall(*call1);
    RememberCall(*call2);
    StandardMessageFields out;
    out.call1 = *call1;
    out.call1SlashR = bits[28];
    out.call2 = *call2;
    out.call2SlashR = bits[57];
    out.ackR = bits[58];
    out.gridOrReport = *gridOrReport;
    return out;
}

std::optional<uint32_t> PackStandardCall28(const std::string& call) {
    if (call.empty() || call.front() == 'Q') return std::nullopt;
    for (char c : call) {
        if (!std::isalnum(static_cast<unsigned char>(c)) || std::islower(static_cast<unsigned char>(c))) return std::nullopt;
    }
    if (call == "CQ" || call == "DE" || call == "QRZ") return std::nullopt;
    const auto packed = EncodeC28(call);
    if (!packed) return std::nullopt;
    const auto back = DecodeC28(*packed);
    if (!back || *back != call) return std::nullopt;
    return packed;
}

std::optional<std::string> UnpackStandardCall28(uint32_t c28) {
    if (c28 < kStandardCallBase) return std::nullopt;
    return DecodeC28(c28);
}

} // namespace hl2::ft8
