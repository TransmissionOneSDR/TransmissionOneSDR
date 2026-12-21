#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

// WSPR call-sign hash (2026-10-08). WSPR's "type 3" message cannot fit a call sign and a six-character locator in 50 bits, so it
// sends a 15-bit hash of the call sign instead; a receiver turns the hash back into a call by remembering the calls it has already
// seen in type 1 and type 2 messages. Our own C++; the hash itself is Bob Jenkins's public-domain lookup3 "hashlittle" with the
// initial value 146 and the result kept to 15 bits, as WSJT-X's wsprd does (see CREDITS.md).
namespace hl2::wspr {

/// The 15-bit hash of a call sign (the call exactly as it is sent: no spaces, no angle brackets).
[[nodiscard]] uint32_t WsprCallHash(const std::string& callsign);

/// Jenkins's lookup3 hashlittle over `length` bytes (exposed for testing against the algorithm's published check values).
[[nodiscard]] uint32_t HashLittle(const void* key, size_t length, uint32_t initialValue);

/// The calls remembered from earlier messages, keyed by their hash; type 3 messages are resolved through it.
class WsprHashTable {
public:
    void Remember(const std::string& callsign, const std::string& locator = {});
    /// True when this call (and, if given, this 4-character locator with it) has been heard before - the check deep decoding relies on.
    [[nodiscard]] bool Knows(const std::string& callsign, const std::string& locator = {}) const;
    /// The locator last seen with this call, or empty.
    [[nodiscard]] std::string Locator(const std::string& callsign) const;
    [[nodiscard]] std::optional<std::string> Find(uint32_t hash) const;
    [[nodiscard]] size_t Size() const { return _calls.size(); }
    /// Every remembered call, for saving between runs (a call's hash is recomputed when it is loaded back).
    [[nodiscard]] std::vector<std::string> Calls() const;

private:
    std::map<uint32_t, std::string> _calls;
    std::map<uint32_t, std::string> _locators;
};

} // namespace hl2::wspr
