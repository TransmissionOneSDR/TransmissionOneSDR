#pragma once

#include <array>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF

// AIS (ship positions) receive, written for this program (2026-12-22). Takes 192 kHz I/Q centred on 162.000 MHz and decodes both
// channels (161.975 and 162.025 MHz): 9600 bit/s GMSK carrying HDLC frames. Which way round the I/Q is does not matter.
namespace hl2::ais {

constexpr double kCentreHz = 162.0e6;

struct Ship {
    std::uint32_t mmsi = 0;
    std::string name;
    std::string callsign;
    bool hasPosition = false;
    double latitude = 0.0;
    double longitude = 0.0;
    bool hasSpeed = false;
    double speedKt = 0.0;
    bool hasCourse = false;
    double courseDeg = 0.0;
    double lastSeen = 0.0;
    int messages = 0;
};

class Decoder {
public:
    Decoder();
    /// `now` is any steady clock in seconds.
    void Feed(std::span<const hl2::protocol2::IqSampleF> samples, double now);
    /// A message's bytes as they arrive (without the check sum). Used by Feed; false when too short to mean anything.
    bool Message(std::span<const std::uint8_t> bytes, double now);
    [[nodiscard]] std::vector<Ship> Snapshot(double now, double maxAge = 600.0);
    [[nodiscard]] std::uint64_t Messages() const { return _messages; }

private:
    struct Channel {
        double step = 0.0;        // radians a sample that bring this channel to zero
        double phase = 0.0;
        std::vector<std::complex<float>> history;
        std::size_t at = 0;
        std::complex<float> last{1.0f, 0.0f};
        float average = 0.0f;     // the frequency error, taken off before slicing
        float clock = 0.0f;       // 0..1 through the current bit
        bool level = false;       // the sliced signal now
        bool sampled = false;     // and at the previous bit, for NRZI
        std::uint8_t window = 0;  // the last eight bits, to see flags
        int ones = 0;
        bool inFrame = false;
        std::vector<std::uint8_t> bits;
    };
    void Bit(Channel& c, int bit, double now);

    std::vector<float> _taps;
    std::array<Channel, 2> _channels;
    std::map<std::uint32_t, Ship> _ships;
    std::uint64_t _messages = 0;
};

/// The HDLC check sum (CRC-16/X-25) that follows a message, low byte first.
[[nodiscard]] std::uint16_t CheckSum(std::span<const std::uint8_t> bytes);

} // namespace hl2::ais
