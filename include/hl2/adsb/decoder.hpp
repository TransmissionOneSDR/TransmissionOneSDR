#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF

// ADS-B (Mode S extended squitter, 1090 MHz) receive, written for this program (2026-12-22). Takes I/Q at 2.0 MS/s, finds the
// messages, checks their CRC and keeps a table of the aircraft heard. Only messages with a good CRC are used (no error repair).
namespace hl2::adsb {

constexpr int kSampleRateHz = 2000000;

struct Aircraft {
    std::uint32_t icao = 0;
    std::string callsign;
    bool hasAltitude = false;
    int altitudeFt = 0;
    bool hasVelocity = false;
    double speedKt = 0.0;
    double headingDeg = 0.0;
    int verticalFtPerMin = 0;
    bool hasPosition = false;
    double latitude = 0.0;
    double longitude = 0.0;
    double lastSeen = 0.0;   // seconds, on the clock passed to Feed
    int messages = 0;
};

class Decoder {
public:
    /// `now` is any steady clock in seconds.
    void Feed(std::span<const hl2::protocol2::IqSampleF> samples, double now);
    /// One 14-byte message (also used by Feed). False when the CRC is wrong or it is not an extended squitter.
    bool Message(const std::array<std::uint8_t, 14>& frame, double now);
    /// The aircraft heard in the last `maxAge` seconds; older ones are forgotten.
    [[nodiscard]] std::vector<Aircraft> Snapshot(double now, double maxAge = 60.0);
    [[nodiscard]] std::uint64_t Messages() const { return _messages; }

private:
    struct Position {
        int latitude = 0;
        int longitude = 0;
        double time = -1000.0;
    };
    struct Track {
        Aircraft aircraft;
        std::array<Position, 2> cpr{};   // [even], [odd]
    };
    std::map<std::uint32_t, Track> _tracks;
    std::vector<float> _magnitude;   // samples not yet searched
    std::uint64_t _messages = 0;
};

/// The 24-bit Mode S parity of a whole 14-byte message: zero when an extended squitter arrived intact.
[[nodiscard]] std::uint32_t Crc(const std::array<std::uint8_t, 14>& frame);

} // namespace hl2::adsb
