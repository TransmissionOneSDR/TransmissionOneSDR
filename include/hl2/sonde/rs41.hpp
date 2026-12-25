#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numbers>
#include <span>
#include <string>
#include <vector>

#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF
#include "hl2/rx888/ddc.hpp"              // DesignLowPass

// Weather balloons: the Vaisala RS41 radiosonde, the one most weather services (the UK's included) send up. It transmits between 400
// and 406 MHz: frequency shift keying, 4800 bits a second, one frame a second with its serial number and GPS position.
// A frame is used only where its blocks' checksums are right; the frame's Reed-Solomon error correction is not applied, so a weak
// signal loses more frames than it need. Fed 192 kHz I/Q with the sonde within a few kHz of the middle.
namespace hl2::sonde {

struct Report {
    std::string serial;
    int frame = 0;
    double batteryV = 0.0;
    bool hasPosition = false;
    double latitude = 0.0, longitude = 0.0, altitudeM = 0.0;
    double climbMs = 0.0, speedMs = 0.0, headingDeg = 0.0;
    int satellites = 0;
};

namespace rs41 {

/// The header as it arrives, first byte first, each byte lowest bit first.
constexpr std::array<std::uint8_t, 8> kHeader{0x10, 0xB6, 0xCA, 0x11, 0x22, 0x96, 0x12, 0xF8};
/// Every byte on air is XORed with this, repeating from the start of the header.
constexpr std::array<std::uint8_t, 64> kMask{
    0x96, 0x83, 0x3E, 0x51, 0xB1, 0x49, 0x08, 0x98, 0x32, 0x05, 0x59, 0x0E, 0xF9, 0x44, 0xC6, 0x26, 0x21, 0x60, 0xC2, 0xEA, 0x79, 0x5D,
    0x6D, 0xA1, 0x54, 0x69, 0x47, 0x0C, 0xDC, 0xE8, 0x5C, 0xF1, 0xF7, 0x76, 0x82, 0x7F, 0x07, 0x99, 0xA2, 0x2C, 0x93, 0x7C, 0x30, 0x63,
    0xF5, 0x10, 0x2E, 0x61, 0xD0, 0xBC, 0xB4, 0xB6, 0x06, 0xAA, 0xF4, 0x23, 0x78, 0x6E, 0x3B, 0xAE, 0xBF, 0x7B, 0x4C, 0xC1};

constexpr std::size_t kShortFrame = 320, kLongFrame = 518;
constexpr std::size_t kTypeAt = 0x38;   // 0x0F: a short frame, 0xF0: a long one; the blocks follow

/// CRC-16/CCITT-FALSE, sent low byte first after each block's data.
[[nodiscard]] inline std::uint16_t Crc(std::span<const std::uint8_t> data) {
    std::uint16_t crc = 0xFFFF;
    for (const std::uint8_t byte : data) {
        crc = static_cast<std::uint16_t>(crc ^ (byte << 8));
        for (int n = 0; n < 8; ++n) crc = static_cast<std::uint16_t>(crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}

/// What a frame (with the mask taken off) says. False without a sound status block, which holds the serial number.
[[nodiscard]] inline bool Read(std::span<const std::uint8_t> frame, Report& out) {
    // The data of the first block of this kind whose checksum is right.
    const auto block = [frame](std::uint8_t id, std::uint8_t length) -> const std::uint8_t* {
        for (std::size_t at = kTypeAt + 1; at + 4 + length <= frame.size(); ++at) {
            if (frame[at] != id || frame[at + 1] != length) continue;
            const std::uint8_t* data = frame.data() + at + 2;
            const std::uint16_t sent = static_cast<std::uint16_t>(data[length] | (data[length + 1] << 8));
            if (Crc({data, length}) == sent) return data;
        }
        return nullptr;
    };
    const auto little = [](const std::uint8_t* p, int bytes) {
        std::uint32_t v = 0;
        for (int n = 0; n < bytes; ++n) v |= static_cast<std::uint32_t>(p[n]) << (8 * n);
        return v;
    };

    const std::uint8_t* status = block(0x79, 0x28);
    if (!status) return false;
    out = Report{};
    out.frame = static_cast<int>(little(status, 2));
    for (int n = 0; n < 8; ++n) {
        const char c = static_cast<char>(status[2 + n]);
        if (c > ' ' && c < 127) out.serial += c;
    }
    out.batteryV = status[10] / 10.0;
    if (out.serial.empty()) return false;

    const std::uint8_t* gps = block(0x7B, 0x15);
    if (!gps) return true;
    // Earth-centred position in cm and speed in cm/s.
    double x[3], v[3];
    for (int n = 0; n < 3; ++n) {
        x[n] = static_cast<std::int32_t>(little(gps + 4 * n, 4)) / 100.0;
        v[n] = static_cast<std::int16_t>(little(gps + 12 + 2 * n, 2)) / 100.0;
    }
    out.satellites = gps[18];
    const double p = std::hypot(x[0], x[1]);
    if (std::hypot(p, x[2]) < 6.3e6) return true;   // no fix yet
    // To latitude, longitude and height on WGS 84 (Bowring).
    constexpr double a = 6378137.0, f = 1.0 / 298.257223563, b = a * (1.0 - f), e2 = f * (2.0 - f), ep2 = e2 / (1.0 - e2);
    const double theta = std::atan2(x[2] * a, p * b);
    const double lat = std::atan2(x[2] + ep2 * b * std::pow(std::sin(theta), 3), p - e2 * a * std::pow(std::cos(theta), 3));
    const double lon = std::atan2(x[1], x[0]);
    const double n = a / std::sqrt(1.0 - e2 * std::sin(lat) * std::sin(lat));
    out.hasPosition = true;
    out.latitude = lat * 180.0 / std::numbers::pi;
    out.longitude = lon * 180.0 / std::numbers::pi;
    out.altitudeM = p / std::cos(lat) - n;
    const double east = -std::sin(lon) * v[0] + std::cos(lon) * v[1];
    const double north = -std::sin(lat) * std::cos(lon) * v[0] - std::sin(lat) * std::sin(lon) * v[1] + std::cos(lat) * v[2];
    out.climbMs = std::cos(lat) * std::cos(lon) * v[0] + std::cos(lat) * std::sin(lon) * v[1] + std::sin(lat) * v[2];
    out.speedMs = std::hypot(east, north);
    out.headingDeg = std::fmod(std::atan2(east, north) * 180.0 / std::numbers::pi + 360.0, 360.0);
    return true;
}

} // namespace rs41

class Rs41Decoder {
public:
    Rs41Decoder() : _taps(hl2::rx888::DesignLowPass(192000.0, 7000.0, 17000.0, 50.0)), _history(_taps.size() * 2) {}

    /// Appends a report for each frame read.
    void Feed(std::span<const hl2::protocol2::IqSampleF> iq, std::vector<Report>& reports) {
        const std::size_t n = _taps.size();
        for (const auto& sample : iq) {
            _history[_at] = _history[_at + n] = {sample.i, sample.q};
            _at = (_at + 1) % n;
            if (++_count < 4) continue;   // 48 kHz from here: ten samples a bit
            _count = 0;
            std::complex<float> sum{};
            const std::complex<float>* h = &_history[_at];
            for (std::size_t t = 0; t < n; ++t) sum += _taps[t] * h[t];
            const std::complex<float> turn = sum * std::conj(_last);
            _last = sum;
            Demodulate(std::atan2(turn.imag(), turn.real()), reports);
        }
    }
    [[nodiscard]] std::uint64_t Frames() const { return _frames; }   // headers found, sound or not

private:
    static constexpr int kPerBit = 10;

    void Demodulate(float turned, std::vector<Report>& reports) {
        // The sonde and receiver are never quite on the same frequency: the long-run average is taken off.
        _middle += (turned - _middle) / 4800.0f;
        const float now = turned - _middle;
        _sum += now - _bit[_phase];
        _bit[_phase] = now;
        _phase = (_phase + 1) % kPerBit;
        // A change of tone crosses zero half a bit before the best moment to read the bit: pull the bit clock towards that.
        if ((_sum > 0.0f) != _high) _clock += 0.08f * (kPerBit / 2.0f - _clock);
        _high = _sum > 0.0f;
        _clock += 1.0f;
        if (_clock < kPerBit) return;
        _clock -= kPerBit;
        Bit(_high, reports);
    }

    void Bit(bool one, std::vector<Report>& reports) {
        if (_frame.empty()) {   // hunting for the header, either way up
            _register = (_register >> 1) | (static_cast<std::uint64_t>(one) << 63);
            std::uint64_t header = 0;
            for (int n = 0; n < 8; ++n) header |= static_cast<std::uint64_t>(rs41::kHeader[static_cast<std::size_t>(n)]) << (8 * n);
            const int wrong = std::popcount(_register ^ header);
            if (wrong > 4 && wrong < 60) return;
            _inverted = wrong >= 60;
            for (std::size_t n = 0; n < 8; ++n) _frame.push_back(static_cast<std::uint8_t>(rs41::kHeader[n] ^ rs41::kMask[n]));
            _byte = 0;
            _bits = 0;
            _length = rs41::kShortFrame;
            _register = 0;
            ++_frames;
            return;
        }
        _byte = static_cast<std::uint8_t>(_byte | ((one != _inverted ? 1u : 0u) << _bits));
        if (++_bits < 8) return;
        _frame.push_back(static_cast<std::uint8_t>(_byte ^ rs41::kMask[_frame.size() % rs41::kMask.size()]));
        _byte = 0;
        _bits = 0;
        if (_frame.size() == rs41::kTypeAt + 1)
            _length = std::popcount(static_cast<unsigned>(_frame.back() ^ 0x0Fu)) <= 3 ? rs41::kShortFrame : rs41::kLongFrame;
        if (_frame.size() < _length) return;
        Report report;
        if (rs41::Read(_frame, report)) reports.push_back(std::move(report));
        _frame.clear();
    }

    std::vector<float> _taps;
    std::vector<std::complex<float>> _history;
    std::size_t _at = 0;
    int _count = 0;
    std::complex<float> _last{};
    float _middle = 0.0f;
    std::array<float, kPerBit> _bit{};
    int _phase = 0;
    float _sum = 0.0f;
    bool _high = false;
    float _clock = 0.0f;
    std::uint64_t _register = 0;
    std::vector<std::uint8_t> _frame;   // empty while hunting
    bool _inverted = false;
    std::uint8_t _byte = 0;
    int _bits = 0;
    std::size_t _length = rs41::kShortFrame;
    std::uint64_t _frames = 0;
};

} // namespace hl2::sonde
