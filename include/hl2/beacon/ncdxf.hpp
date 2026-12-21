#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

// NCDXF/IARU International Beacon Project schedule (2026-10-22). Eighteen beacons share five frequencies on a repeating three-minute
// cycle of eighteen 10-second slots; in slot s the beacon on frequency number f (0 = 14.100 ... 4 = 28.200 MHz) is beacon number
// (s - f) mod 18, so each beacon steps up one frequency in each following slot. Table and schedule from ncdxf.org (beacon list and
// schedule pages); the list and its grid squares were checked against them on 2026-10-22. YV5B (Caracas) is reported off the air.
// Each transmission is the callsign in CW at 100 W followed by four one-second dashes at 100 W, 10 W, 1 W and 0.1 W.
namespace hl2::beacon {

struct Beacon {
    std::string_view call;
    std::string_view place;
    std::string_view grid;
    bool reportedOff;   // the NCDXF site marks it out of service
};

inline constexpr std::array<Beacon, 18> kBeacons = {{
    {"4U1UN", "New York City", "FN30as", false},
    {"VE8AT", "Inuvik, NT", "CP38gh", false},
    {"W6WX", "Mt. Umunhum, CA", "CM97bd", false},
    {"KH6RS", "Maui, HI", "BL10ts", false},
    {"ZL6B", "Masterton, NZ", "RE78tw", false},
    {"VK6RBP", "Rolystone, W. Australia", "OF87av", false},
    {"JA2IGY", "Mt. Asama, Japan", "PM84jk", false},
    {"RR9O", "Novosibirsk", "NO14kx", false},
    {"VR2B", "Hong Kong", "OL72bg", false},
    {"4S7B", "Colombo, Sri Lanka", "MJ96wv", false},
    {"ZS6DN", "Pretoria, S. Africa", "KG33xi", false},
    {"5Z4B", "Kikuyu, Kenya", "KI88hr", false},
    {"4X6TU", "Tel Aviv", "KM72jb", false},
    {"OH2B", "Lohja, Finland", "KP20eh", false},
    {"CS3B", "Sao Jorge, Madeira", "IM12jt", false},
    {"LU4AA", "Buenos Aires", "GF05tj", false},
    {"OA4B", "Lima, Peru", "FH17mw", false},
    {"YV5B", "Caracas, Venezuela", "FK60nd", true},
}};

inline constexpr std::array<double, 5> kFrequenciesHz = {14'100'000.0, 18'110'000.0, 21'150'000.0, 24'930'000.0, 28'200'000.0};

inline constexpr int kSlotSeconds = 10;
inline constexpr int kCycleSeconds = 180;
inline constexpr int kSlotsPerCycle = 18;

/// Slot (0-17) of the three-minute cycle a UTC time falls in. The cycle starts at every UTC minute divisible by 3.
[[nodiscard]] inline int SlotAt(double unixSeconds) {
    const double inCycle = std::fmod(std::fmod(unixSeconds, kCycleSeconds) + kCycleSeconds, kCycleSeconds);
    return static_cast<int>(inCycle / kSlotSeconds) % kSlotsPerCycle;
}

/// Seconds into the current 10-second slot (0 .. <10).
[[nodiscard]] inline double SecondsIntoSlot(double unixSeconds) {
    const double inCycle = std::fmod(std::fmod(unixSeconds, kCycleSeconds) + kCycleSeconds, kCycleSeconds);
    return std::fmod(inCycle, kSlotSeconds);
}

/// Index into kBeacons of the beacon transmitting on frequency number `frequencyIndex` (0-4) in slot `slot`.
[[nodiscard]] inline int BeaconOnAir(int frequencyIndex, int slot) {
    return (((slot - frequencyIndex) % kSlotsPerCycle) + kSlotsPerCycle) % kSlotsPerCycle;
}

/// The slot (0-17) in which beacon `beaconIndex` transmits on frequency number `frequencyIndex`.
[[nodiscard]] inline int SlotOfBeacon(int beaconIndex, int frequencyIndex) {
    return (((beaconIndex + frequencyIndex) % kSlotsPerCycle) + kSlotsPerCycle) % kSlotsPerCycle;
}

}  // namespace hl2::beacon
