#include "hl2/wspr/wspr_hash.hpp"

#include <cstring>

namespace hl2::wspr {

namespace {

inline uint32_t Rot(uint32_t x, int k) { return (x << k) | (x >> (32 - k)); }

inline void Mix(uint32_t& a, uint32_t& b, uint32_t& c) {
    a -= c; a ^= Rot(c, 4);  c += b;
    b -= a; b ^= Rot(a, 6);  a += c;
    c -= b; c ^= Rot(b, 8);  b += a;
    a -= c; a ^= Rot(c, 16); c += b;
    b -= a; b ^= Rot(a, 19); a += c;
    c -= b; c ^= Rot(b, 4);  b += a;
}

inline void Final(uint32_t& a, uint32_t& b, uint32_t& c) {
    c ^= b; c -= Rot(b, 14);
    a ^= c; a -= Rot(c, 11);
    b ^= a; b -= Rot(a, 25);
    c ^= b; c -= Rot(b, 16);
    a ^= c; a -= Rot(c, 4);
    b ^= a; b -= Rot(a, 14);
    c ^= b; c -= Rot(b, 24);
}

} // namespace

uint32_t HashLittle(const void* key, size_t length, uint32_t initialValue) {
    const auto* k = static_cast<const uint8_t*>(key);
    uint32_t a = 0xdeadbeefu + static_cast<uint32_t>(length) + initialValue;
    uint32_t b = a;
    uint32_t c = a;

    auto word = [](const uint8_t* p) {
        return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
               (static_cast<uint32_t>(p[3]) << 24);
    };

    while (length > 12) {
        a += word(k);
        b += word(k + 4);
        c += word(k + 8);
        Mix(a, b, c);
        length -= 12;
        k += 12;
    }
    switch (length) {
        case 12: c += static_cast<uint32_t>(k[11]) << 24; [[fallthrough]];
        case 11: c += static_cast<uint32_t>(k[10]) << 16; [[fallthrough]];
        case 10: c += static_cast<uint32_t>(k[9]) << 8; [[fallthrough]];
        case 9: c += k[8]; [[fallthrough]];
        case 8: b += static_cast<uint32_t>(k[7]) << 24; [[fallthrough]];
        case 7: b += static_cast<uint32_t>(k[6]) << 16; [[fallthrough]];
        case 6: b += static_cast<uint32_t>(k[5]) << 8; [[fallthrough]];
        case 5: b += k[4]; [[fallthrough]];
        case 4: a += static_cast<uint32_t>(k[3]) << 24; [[fallthrough]];
        case 3: a += static_cast<uint32_t>(k[2]) << 16; [[fallthrough]];
        case 2: a += static_cast<uint32_t>(k[1]) << 8; [[fallthrough]];
        case 1: a += k[0]; break;
        case 0: return c; // nothing left to mix
    }
    Final(a, b, c);
    return c;
}

uint32_t WsprCallHash(const std::string& callsign) {
    const uint32_t hash = HashLittle(callsign.data(), callsign.size(), 146u);
    return callsign.empty() ? hash : (hash & 0x7fffu);
}

void WsprHashTable::Remember(const std::string& callsign, const std::string& locator) {
    if (callsign.empty()) return;
    const uint32_t hash = WsprCallHash(callsign);
    _calls[hash] = callsign;
    if (!locator.empty()) _locators[hash] = locator;
}

std::string WsprHashTable::Locator(const std::string& callsign) const {
    const uint32_t hash = WsprCallHash(callsign);
    const auto call = _calls.find(hash);
    if (call == _calls.end() || call->second != callsign) return {};
    const auto loc = _locators.find(hash);
    return loc == _locators.end() ? std::string{} : loc->second;
}

bool WsprHashTable::Knows(const std::string& callsign, const std::string& locator) const {
    const uint32_t hash = WsprCallHash(callsign);
    const auto call = _calls.find(hash);
    if (call == _calls.end() || call->second != callsign) return false;
    if (locator.empty()) return true;
    const auto loc = _locators.find(hash);
    return loc != _locators.end() && loc->second == locator;
}

std::vector<std::string> WsprHashTable::Calls() const {
    std::vector<std::string> out;
    out.reserve(_calls.size());
    for (const auto& [hash, call] : _calls) out.push_back(call);
    return out;
}

std::optional<std::string> WsprHashTable::Find(uint32_t hash) const {
    const auto it = _calls.find(hash);
    if (it == _calls.end()) return std::nullopt;
    return it->second;
}

} // namespace hl2::wspr
