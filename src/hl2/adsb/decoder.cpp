#include "hl2/adsb/decoder.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::adsb {

namespace {

constexpr std::size_t kPreamble = 16;                 // samples (8 us at 2 MS/s)
constexpr std::size_t kFrame = kPreamble + 112 * 2;   // preamble and a long message

double Mod(double a, double b) {
    const double r = std::fmod(a, b);
    return r < 0.0 ? r + b : r;
}

/// How many longitude zones there are at this latitude (CPR's "NL").
int LongitudeZones(double latitude) {
    const double a = std::abs(latitude);
    if (a >= 87.0) return a > 87.0 ? 1 : 2;
    if (a < 1e-9) return 59;
    const double c = std::cos(std::numbers::pi * a / 180.0);
    const double x = 1.0 - (1.0 - std::cos(std::numbers::pi / 30.0)) / (c * c);
    return static_cast<int>(std::floor(2.0 * std::numbers::pi / std::acos(x)));
}

std::uint32_t Bits(const std::array<std::uint8_t, 14>& frame, int first, int count) {   // bit 1 is the first one sent
    std::uint32_t value = 0;
    for (int i = first - 1; i < first - 1 + count; ++i) value = (value << 1) | ((frame[static_cast<std::size_t>(i / 8)] >> (7 - i % 8)) & 1u);
    return value;
}

} // namespace

std::uint32_t Crc(const std::array<std::uint8_t, 14>& frame) {
    std::uint32_t crc = 0;
    for (std::size_t i = 0; i < 11; ++i) {
        crc ^= static_cast<std::uint32_t>(frame[i]) << 16;
        for (int bit = 0; bit < 8; ++bit) crc = (crc & 0x800000u) ? ((crc << 1) ^ 0xFFF409u) : (crc << 1);
    }
    return (crc ^ (static_cast<std::uint32_t>(frame[11]) << 16 | static_cast<std::uint32_t>(frame[12]) << 8 | frame[13])) & 0xFFFFFFu;
}

bool Decoder::Message(const std::array<std::uint8_t, 14>& frame, double now) {
    const int format = frame[0] >> 3;
    if ((format != 17 && format != 18) || Crc(frame) != 0) return false;
    ++_messages;
    const std::uint32_t icao = Bits(frame, 9, 24);
    Track& track = _tracks[icao];
    Aircraft& a = track.aircraft;
    a.icao = icao;
    a.lastSeen = now;
    ++a.messages;

    const std::uint32_t type = Bits(frame, 33, 5);
    if (type >= 1 && type <= 4) {   // identification
        static constexpr char kLetters[] = "#ABCDEFGHIJKLMNOPQRSTUVWXYZ##### ###############0123456789######";
        std::string name;
        for (int i = 0; i < 8; ++i) name += kLetters[Bits(frame, 41 + i * 6, 6)];
        std::erase(name, '#');
        while (!name.empty() && name.back() == ' ') name.pop_back();
        a.callsign = name;
    } else if (type >= 9 && type <= 18) {   // airborne position
        const std::uint32_t altitude = Bits(frame, 41, 12);
        if (altitude & 0x10u) {   // the Q bit: steps of 25 ft (the other coding, only above 50,175 ft, is not decoded)
            a.altitudeFt = static_cast<int>((altitude >> 5) << 4 | (altitude & 0x0Fu)) * 25 - 1000;
            a.hasAltitude = true;
        }
        const int odd = static_cast<int>(Bits(frame, 54, 1));
        track.cpr[static_cast<std::size_t>(odd)] = {static_cast<int>(Bits(frame, 55, 17)), static_cast<int>(Bits(frame, 72, 17)), now};
        const Position& even = track.cpr[0];
        const Position& oddOne = track.cpr[1];
        if (std::abs(even.time - oddOne.time) > 10.0) return true;   // a fix needs one of each, close together
        const double latE = even.latitude / 131072.0, lonE = even.longitude / 131072.0;
        const double latO = oddOne.latitude / 131072.0, lonO = oddOne.longitude / 131072.0;
        const double j = std::floor(59.0 * latE - 60.0 * latO + 0.5);
        double latitudeE = 360.0 / 60.0 * (Mod(j, 60.0) + latE);
        double latitudeO = 360.0 / 59.0 * (Mod(j, 59.0) + latO);
        if (latitudeE >= 270.0) latitudeE -= 360.0;
        if (latitudeO >= 270.0) latitudeO -= 360.0;
        const int zones = LongitudeZones(latitudeE);
        if (zones != LongitudeZones(latitudeO) || std::abs(latitudeE) > 90.0 || std::abs(latitudeO) > 90.0) return true;
        const int n = std::max(zones - odd, 1);
        const double m = std::floor(lonE * (zones - 1) - lonO * zones + 0.5);
        double longitude = 360.0 / n * (Mod(m, n) + (odd ? lonO : lonE));
        if (longitude >= 180.0) longitude -= 360.0;
        a.latitude = odd ? latitudeO : latitudeE;
        a.longitude = longitude;
        a.hasPosition = true;
    } else if (type == 19) {   // velocity
        const std::uint32_t subtype = Bits(frame, 38, 3);
        const double unit = (subtype == 2 || subtype == 4) ? 4.0 : 1.0;
        if (subtype == 1 || subtype == 2) {   // over the ground
            const int ew = static_cast<int>(Bits(frame, 47, 10)), ns = static_cast<int>(Bits(frame, 58, 10));
            if (ew && ns) {
                const double east = (Bits(frame, 46, 1) ? -1.0 : 1.0) * (ew - 1) * unit;
                const double north = (Bits(frame, 57, 1) ? -1.0 : 1.0) * (ns - 1) * unit;
                a.speedKt = std::hypot(east, north);
                a.headingDeg = Mod(std::atan2(east, north) * 180.0 / std::numbers::pi, 360.0);
                a.hasVelocity = true;
            }
        } else if (subtype == 3 || subtype == 4) {   // through the air
            const int speed = static_cast<int>(Bits(frame, 58, 10));
            if (speed && Bits(frame, 46, 1)) {
                a.speedKt = (speed - 1) * unit;
                a.headingDeg = Bits(frame, 47, 10) * 360.0 / 1024.0;
                a.hasVelocity = true;
            }
        }
        if (const int rate = static_cast<int>(Bits(frame, 70, 9))) a.verticalFtPerMin = (Bits(frame, 69, 1) ? -1 : 1) * (rate - 1) * 64;
    }
    return true;
}

void Decoder::Feed(std::span<const hl2::protocol2::IqSampleF> samples, double now) {
    _magnitude.reserve(_magnitude.size() + samples.size());
    for (const auto& s : samples) _magnitude.push_back(std::sqrt(s.i * s.i + s.q * s.q));
    std::size_t at = 0;
    while (at + kFrame <= _magnitude.size()) {
        const float* m = &_magnitude[at];
        // The preamble: pulses at 0, 1, 3.5 and 4.5 us, quiet between and after them.
        if (!(m[0] > m[1] && m[1] < m[2] && m[2] > m[3] && m[3] < m[0] && m[4] < m[0] && m[5] < m[0] && m[6] < m[0] && m[7] > m[8] &&
              m[8] < m[9] && m[9] > m[6])) {
            ++at;
            continue;
        }
        const float high = (m[0] + m[2] + m[7] + m[9]) / 6.0f;
        if (m[4] >= high || m[5] >= high || m[11] >= high || m[12] >= high || m[13] >= high || m[14] >= high) {
            ++at;
            continue;
        }
        std::array<std::uint8_t, 14> frame{};
        for (std::size_t bit = 0; bit < 112; ++bit)
            if (m[kPreamble + bit * 2] > m[kPreamble + bit * 2 + 1]) frame[bit / 8] |= static_cast<std::uint8_t>(0x80u >> (bit % 8));
        at += Message(frame, now) ? kFrame : 1;
    }
    _magnitude.erase(_magnitude.begin(), _magnitude.begin() + static_cast<std::ptrdiff_t>(at));
}

std::vector<Aircraft> Decoder::Snapshot(double now, double maxAge) {
    std::erase_if(_tracks, [&](const auto& entry) { return now - entry.second.aircraft.lastSeen > maxAge; });
    std::vector<Aircraft> list;
    list.reserve(_tracks.size());
    for (const auto& [icao, track] : _tracks) list.push_back(track.aircraft);
    return list;
}

} // namespace hl2::adsb
