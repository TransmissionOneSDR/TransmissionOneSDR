#include "hl2/ais/decoder.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "hl2/rx888/ddc.hpp"   // DesignLowPass

namespace hl2::ais {

namespace {

std::int64_t Bits(std::span<const std::uint8_t> bytes, std::size_t first, int count) {
    std::int64_t value = 0;
    for (std::size_t i = first; i < first + static_cast<std::size_t>(count); ++i)
        value = (value << 1) | (i / 8 < bytes.size() ? (bytes[i / 8] >> (7 - i % 8)) & 1 : 0);
    return value;
}

std::int64_t Signed(std::span<const std::uint8_t> bytes, std::size_t first, int count) {
    const std::int64_t value = Bits(bytes, first, count);
    return (value >> (count - 1)) ? value - (std::int64_t{1} << count) : value;
}

std::string Text(std::span<const std::uint8_t> bytes, std::size_t first, int characters) {
    std::string text;
    for (int i = 0; i < characters; ++i) {
        const int v = static_cast<int>(Bits(bytes, first + static_cast<std::size_t>(i) * 6, 6));
        if (v == 0) break;   // '@' ends the text
        text += static_cast<char>(v < 32 ? v + 64 : v);
    }
    while (!text.empty() && text.back() == ' ') text.pop_back();
    return text;
}

} // namespace

std::uint16_t CheckSum(std::span<const std::uint8_t> bytes) {
    std::uint16_t crc = 0xFFFF;
    for (const std::uint8_t byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = static_cast<std::uint16_t>((crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1);
    }
    return static_cast<std::uint16_t>(~crc);
}

Decoder::Decoder() : _taps(hl2::rx888::DesignLowPass(192000.0, 7000.0, 13000.0, 50.0)) {
    for (std::size_t n = 0; n < _channels.size(); ++n) {
        _channels[n].step = 2.0 * std::numbers::pi * (n == 0 ? 25000.0 : -25000.0) / 192000.0;
        _channels[n].history.assign(_taps.size() * 2, {});
    }
}

void Decoder::Feed(std::span<const hl2::protocol2::IqSampleF> samples, double now) {
    const std::size_t taps = _taps.size();
    for (Channel& c : _channels) {
        for (const auto& s : samples) {
            const std::complex<float> mixed = std::complex<float>(s.i, s.q) * std::polar(1.0f, static_cast<float>(c.phase));
            c.phase = std::fmod(c.phase + c.step, 2.0 * std::numbers::pi);
            c.history[c.at] = c.history[c.at + taps] = mixed;
            c.at = (c.at + 1) % taps;
            std::complex<float> sum{};
            const std::complex<float>* h = &c.history[c.at];
            for (std::size_t t = 0; t < taps; ++t) sum += _taps[t] * h[t];
            const std::complex<float> turn = sum * std::conj(c.last);
            c.last = sum;
            const float deviation = std::atan2(turn.imag(), turn.real());
            c.average += (deviation - c.average) / 600.0f;
            const bool level = deviation > c.average;

            constexpr float kPerSample = 9600.0f / 192000.0f;
            const float before = c.clock;
            c.clock += kPerSample;
            if (level != c.level) {   // bits change at the start of a bit: pull the clock towards that
                c.level = level;
                c.clock += (c.clock < 0.5f ? -c.clock : 1.0f - c.clock) * 0.2f;
            }
            if (before < 0.5f && c.clock >= 0.5f) {   // the middle of the bit
                Bit(c, level == c.sampled ? 1 : 0, now);   // NRZI: no change is a one
                c.sampled = level;
            }
            if (c.clock >= 1.0f) c.clock -= 1.0f;
        }
    }
}

void Decoder::Bit(Channel& c, int bit, double now) {
    c.window = static_cast<std::uint8_t>((c.window << 1) | bit);
    if (c.window == 0x7E) {   // a flag: what was gathered since the last one may be a message
        if (c.inFrame && c.bits.size() >= 7 + 8 * 8 && (c.bits.size() - 7) % 8 == 0) {
            std::vector<std::uint8_t> bytes((c.bits.size() - 7) / 8, 0);   // the last 7 bits are the flag's own
            for (std::size_t i = 0; i < bytes.size() * 8; ++i) bytes[i / 8] |= static_cast<std::uint8_t>(c.bits[i] << (i % 8));
            const std::span<const std::uint8_t> body{bytes.data(), bytes.size() - 2};
            if (CheckSum(body) == (bytes[bytes.size() - 2] | bytes.back() << 8)) Message(body, now);
        }
        c.inFrame = true;
        c.ones = 0;
        c.bits.clear();
        return;
    }
    if (!c.inFrame) return;
    if (c.ones == 5 && !bit) {   // a stuffed zero
        c.ones = 0;
        return;
    }
    c.ones = bit ? c.ones + 1 : 0;
    c.bits.push_back(static_cast<std::uint8_t>(bit));
    if (c.ones > 6 || c.bits.size() > 1300) c.inFrame = false;
}

bool Decoder::Message(std::span<const std::uint8_t> bytes, double now) {
    if (bytes.size() < 20) return false;
    const int type = static_cast<int>(Bits(bytes, 0, 6));
    const auto mmsi = static_cast<std::uint32_t>(Bits(bytes, 8, 30));
    const bool classA = type >= 1 && type <= 3;
    if (!classA && type != 5 && type != 18 && type != 24) return false;
    ++_messages;
    Ship& ship = _ships[mmsi];
    ship.mmsi = mmsi;
    ship.lastSeen = now;
    ++ship.messages;
    if (classA || type == 18) {
        const std::size_t speedAt = classA ? 50 : 46;
        const auto speed = Bits(bytes, speedAt, 10);
        if (speed < 1023) ship.speedKt = speed / 10.0, ship.hasSpeed = true;
        const double longitude = Signed(bytes, speedAt + 11, 28) / 600000.0;
        const double latitude = Signed(bytes, speedAt + 39, 27) / 600000.0;
        if (std::abs(longitude) <= 180.0 && std::abs(latitude) <= 90.0)
            ship.latitude = latitude, ship.longitude = longitude, ship.hasPosition = true;
        const auto course = Bits(bytes, speedAt + 66, 12);
        if (course < 3600) ship.courseDeg = course / 10.0, ship.hasCourse = true;
    } else if (type == 5 && bytes.size() >= 53) {
        ship.callsign = Text(bytes, 70, 7);
        ship.name = Text(bytes, 112, 20);
    } else if (type == 24 && Bits(bytes, 38, 2) == 0) {
        ship.name = Text(bytes, 40, 20);
    } else if (type == 24 && Bits(bytes, 38, 2) == 1) {
        ship.callsign = Text(bytes, 90, 7);
    }
    return true;
}

std::vector<Ship> Decoder::Snapshot(double now, double maxAge) {
    std::erase_if(_ships, [&](const auto& entry) { return now - entry.second.lastSeen > maxAge; });
    std::vector<Ship> list;
    list.reserve(_ships.size());
    for (const auto& [mmsi, ship] : _ships) list.push_back(ship);
    return list;
}

} // namespace hl2::ais
