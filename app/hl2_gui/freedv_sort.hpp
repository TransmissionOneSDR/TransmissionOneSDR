#pragma once

// Sort orders for the FreeDV Reporter's station list, in its window and in its HUD (2026-12-20). No Qt, so it can be tested.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>

namespace hl2::gui {

enum class FreeDvSortOrder : int {
    TransmittingFirst = 0,   // stations that are transmitting, then by call sign (the HUD's order until now)
    Callsign,
    Frequency,
    Mode,
    Location,
    Distance,                // nearest to my grid square first
    NewestFirst,
    OldestFirst,             // the order they arrived in (the window's order until now)
    Count
};

inline const char* FreeDvSortName(FreeDvSortOrder order) {
    switch (order) {
        case FreeDvSortOrder::TransmittingFirst: return "Transmitting first";
        case FreeDvSortOrder::Callsign:          return "Call sign (A-Z)";
        case FreeDvSortOrder::Frequency:         return "Frequency (low to high)";
        case FreeDvSortOrder::Mode:              return "Mode";
        case FreeDvSortOrder::Location:          return "Location (A-Z)";
        case FreeDvSortOrder::Distance:          return "Distance from me (nearest first)";
        case FreeDvSortOrder::NewestFirst:       return "Newest first";
        case FreeDvSortOrder::OldestFirst:       return "Oldest first (as they arrived)";
        default:                                 return "";
    }
}

struct FreeDvSortRow {
    std::string callsign, mode, location;
    double mhz = 0.0;              // 0 = not known
    bool transmitting = false;
    std::int64_t joinedMs = 0;     // when the station appeared in the list
    double distanceKm = -1.0;      // < 0 = not known
};

// Great-circle distance in km between two points given in degrees.
inline double FreeDvDistanceKm(double lat1, double lon1, double lat2, double lon2) {
    constexpr double kDeg = 3.14159265358979323846 / 180.0;
    const double dLat = (lat2 - lat1) * kDeg, dLon = (lon2 - lon1) * kDeg;
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2) +
                     std::cos(lat1 * kDeg) * std::cos(lat2 * kDeg) * std::sin(dLon / 2) * std::sin(dLon / 2);
    return 6371.0 * 2.0 * std::atan2(std::sqrt(a), std::sqrt(1.0 - a));
}

namespace detail {
// -1, 0, 1, ignoring case.
inline int CompareText(const std::string& a, const std::string& b) {
    const std::size_t n = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i) {
        const int x = std::tolower(static_cast<unsigned char>(a[i])), y = std::tolower(static_cast<unsigned char>(b[i]));
        if (x != y) return x < y ? -1 : 1;
    }
    return a.size() == b.size() ? 0 : (a.size() < b.size() ? -1 : 1);
}
// A place name is shown with "~ " when it is only somewhere in the grid square: sort without it.
inline std::string PlaceKey(const std::string& s) {
    std::size_t i = 0;
    while (i < s.size() && (s[i] == '~' || s[i] == ' ')) ++i;
    return s.substr(i);
}
}  // namespace detail

// True when a belongs before b. Rows that tie on the chosen key fall back to call sign, so the order never flickers.
inline bool FreeDvLess(FreeDvSortOrder order, const FreeDvSortRow& a, const FreeDvSortRow& b) {
    const auto byCall = [&] { return detail::CompareText(a.callsign, b.callsign) < 0; };
    switch (order) {
        case FreeDvSortOrder::TransmittingFirst:
            if (a.transmitting != b.transmitting) return a.transmitting;
            return byCall();
        case FreeDvSortOrder::Callsign:
            return byCall();
        case FreeDvSortOrder::Frequency:
            if ((a.mhz > 0.0) != (b.mhz > 0.0)) return a.mhz > 0.0;   // unknown last
            if (a.mhz != b.mhz) return a.mhz < b.mhz;
            return byCall();
        case FreeDvSortOrder::Mode: {
            const int c = detail::CompareText(a.mode, b.mode);
            return c != 0 ? c < 0 : byCall();
        }
        case FreeDvSortOrder::Location: {
            const std::string x = detail::PlaceKey(a.location), y = detail::PlaceKey(b.location);
            if (x.empty() != y.empty()) return !x.empty();   // unknown last
            const int c = detail::CompareText(x, y);
            return c != 0 ? c < 0 : byCall();
        }
        case FreeDvSortOrder::Distance:
            if ((a.distanceKm >= 0.0) != (b.distanceKm >= 0.0)) return a.distanceKm >= 0.0;   // unknown last
            if (a.distanceKm != b.distanceKm) return a.distanceKm < b.distanceKm;
            return byCall();
        case FreeDvSortOrder::NewestFirst:
            if (a.joinedMs != b.joinedMs) return a.joinedMs > b.joinedMs;
            return byCall();
        case FreeDvSortOrder::OldestFirst:
            if (a.joinedMs != b.joinedMs) return a.joinedMs < b.joinedMs;
            return byCall();
        default:
            return byCall();
    }
}

}  // namespace hl2::gui
