#pragma once

#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF
#include "hl2/rx888/ddc.hpp"              // DesignLowPass

// APRS (amateur radio position reports, 144.800 MHz in Europe) receive, written for this program (2026-12-22). Takes 192 kHz I/Q
// tuned to the channel: FM carrying 1200 bit/s tones (1200 / 2200 Hz), AX.25 frames. Frames with a wrong check sum are dropped.
namespace hl2::aprs {

struct Position {
    double latitude = 0.0;
    double longitude = 0.0;
    std::string comment;
};

struct Packet {
    std::string from;
    std::string via;
    std::string info;                   // the report as sent
    std::optional<Position> position;   // when the report carries one this program reads
};

/// The AX.25 frame check sum (CRC-16, X.25).
[[nodiscard]] inline std::uint16_t CheckSum(std::span<const std::uint8_t> bytes) {
    std::uint16_t crc = 0xFFFF;
    for (const std::uint8_t byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = static_cast<std::uint16_t>((crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1);
    }
    return static_cast<std::uint16_t>(~crc);
}

namespace detail {

// "5130.00N" / "00007.50W": degrees and minutes. Spaces (a deliberately vague position) count as zeros.
[[nodiscard]] inline std::optional<double> Degrees(std::string_view text, int degreeDigits, char positive, char negative) {
    double degrees = 0.0, minutes = 0.0, scale = 10.0;
    for (int i = 0; i < degreeDigits + 5; ++i) {
        const char c = text[static_cast<std::size_t>(i)];
        if (i == degreeDigits + 2) {
            if (c != '.') return std::nullopt;
            scale = 0.1;
            continue;
        }
        if (c != ' ' && (c < '0' || c > '9')) return std::nullopt;
        const int digit = c == ' ' ? 0 : c - '0';
        if (i < degreeDigits) degrees = degrees * 10 + digit;
        else { minutes += digit * scale; scale /= 10.0; }
    }
    const char side = text[static_cast<std::size_t>(degreeDigits + 5)];
    if (side != positive && side != negative) return std::nullopt;
    const double value = degrees + minutes / 60.0;
    return side == positive ? value : -value;
}

// The plain and the compressed forms, starting at the position itself.
[[nodiscard]] inline std::optional<Position> Plain(std::string_view s) {
    if (s.size() >= 19 && s[0] >= '0' && s[0] <= '9') {
        const auto latitude = Degrees(s.substr(0, 8), 2, 'N', 'S');
        const auto longitude = Degrees(s.substr(9, 9), 3, 'E', 'W');
        if (!latitude || !longitude) return std::nullopt;
        return Position{*latitude, *longitude, std::string(s.substr(19))};
    }
    if (s.size() >= 13) {   // table, four characters of latitude, four of longitude, symbol, three more
        double y = 0.0, x = 0.0;
        for (int i = 1; i <= 8; ++i) {
            const char c = s[static_cast<std::size_t>(i)];
            if (c < '!' || c > '{') return std::nullopt;
            (i <= 4 ? y : x) = (i <= 4 ? y : x) * 91 + (c - 33);
        }
        const Position p{90.0 - y / 380926.0, -180.0 + x / 190463.0, std::string(s.substr(13))};
        if (p.latitude < -90.0 || p.longitude > 180.0) return std::nullopt;
        return p;
    }
    return std::nullopt;
}

// Mic-E: the latitude is packed into the destination call sign, the longitude into the first characters of the report.
[[nodiscard]] inline std::optional<Position> MicE(std::string_view destination, std::string_view info) {
    if (destination.size() < 6 || info.size() < 9) return std::nullopt;
    std::array<int, 6> digit{};
    for (int i = 0; i < 6; ++i) {
        const char c = destination[static_cast<std::size_t>(i)];
        if (c >= '0' && c <= '9') digit[static_cast<std::size_t>(i)] = c - '0';
        else if (c >= 'A' && c <= 'J') digit[static_cast<std::size_t>(i)] = c - 'A';
        else if (c >= 'P' && c <= 'Y') digit[static_cast<std::size_t>(i)] = c - 'P';
        else if (c == 'K' || c == 'L' || c == 'Z') digit[static_cast<std::size_t>(i)] = 0;
        else return std::nullopt;
    }
    double latitude = digit[0] * 10 + digit[1] + (digit[2] * 10 + digit[3] + (digit[4] * 10 + digit[5]) / 100.0) / 60.0;
    if (destination[3] < 'P') latitude = -latitude;
    int degrees = static_cast<unsigned char>(info[1]) - 28;
    if (destination[4] >= 'P') degrees += 100;
    if (degrees >= 180 && degrees <= 189) degrees -= 80;
    else if (degrees >= 190 && degrees <= 199) degrees -= 190;
    int minutes = static_cast<unsigned char>(info[2]) - 28;
    if (minutes >= 60) minutes -= 60;
    const int hundredths = static_cast<unsigned char>(info[3]) - 28;
    if (degrees < 0 || degrees > 179 || minutes < 0 || hundredths < 0 || hundredths > 99) return std::nullopt;
    double longitude = degrees + (minutes + hundredths / 100.0) / 60.0;
    if (destination[5] >= 'P') longitude = -longitude;
    return Position{latitude, longitude, std::string(info.substr(9))};
}

} // namespace detail

/// The position in a report, if it has one in the plain, compressed or Mic-E form.
[[nodiscard]] inline std::optional<Position> ReadPosition(std::string_view destination, std::string_view info) {
    if (info.empty()) return std::nullopt;
    switch (info[0]) {
    case '!':
    case '=': return detail::Plain(info.substr(1));
    case '/':
    case '@': return info.size() > 8 ? detail::Plain(info.substr(8)) : std::nullopt;   // after the time
    case '`':
    case '\'': return detail::MicE(destination, info);
    default: return std::nullopt;
    }
}

class Decoder {
public:
    Decoder() : _taps(hl2::rx888::DesignLowPass(192000.0, 7000.0, 13000.0, 50.0)), _history(_taps.size() * 2) {}

    void Feed(std::span<const hl2::protocol2::IqSampleF> samples, std::vector<Packet>& out) {
        const std::size_t n = _taps.size();
        for (const auto& s : samples) {
            _history[_at] = _history[_at + n] = {s.i, s.q};
            _at = (_at + 1) % n;
            if (++_count < 4) continue;
            _count = 0;
            std::complex<float> sum{};
            const std::complex<float>* h = &_history[_at];
            for (std::size_t t = 0; t < n; ++t) sum += _taps[t] * h[t];
            const float audio = std::arg(sum * std::conj(_last));   // 48 kHz from here
            _last = sum;
            Audio(audio, out);
        }
    }

private:
    static constexpr std::size_t kBit = 40;   // samples per bit at 48 kHz

    void Audio(float audio, std::vector<Packet>& out) {
        // How much of the last bit's length matches each tone.
        float strength[2];
        for (int tone = 0; tone < 2; ++tone) {
            _phase[tone] += 2.0f * std::numbers::pi_v<float> * (tone ? 2200.0f : 1200.0f) / 48000.0f;
            if (_phase[tone] > 2.0f * std::numbers::pi_v<float>) _phase[tone] -= 2.0f * std::numbers::pi_v<float>;
            _window[tone][_windowAt] = audio * std::polar(1.0f, -_phase[tone]);
            std::complex<float> sum{};
            for (const auto& v : _window[tone]) sum += v;
            strength[tone] = std::norm(sum);
        }
        _windowAt = (_windowAt + 1) % kBit;
        const bool high = strength[1] > strength[0];

        const float before = _clock;
        _clock += 1.0f / kBit;
        if (high != _sliced) {
            _sliced = high;
            _clock += (_clock < 0.5f ? -_clock : 1.0f - _clock) * 0.25f;
        }
        if (before < 0.5f && _clock >= 0.5f) {
            Bit(high == _previous ? 1 : 0, out);   // a change of tone is a 0
            _previous = high;
        }
        if (_clock >= 1.0f) _clock -= 1.0f;
    }

    void Bit(int bit, std::vector<Packet>& out) {
        _register = static_cast<std::uint8_t>((_register >> 1) | (bit << 7));
        if (_register == 0x7E) {   // the flag between frames
            if (_bits == 7 && _frame.size() >= 18) Parse(out);   // seven bits of this flag have been collected
            _frame.clear();
            _bits = 0;
            _byte = 0;
            _ones = 0;
            _receiving = true;
            return;
        }
        if (!_receiving) return;
        if (bit) {
            if (++_ones > 6) _receiving = false;
        } else {
            const bool stuffed = _ones == 5;   // inserted by the sender so data never looks like a flag
            _ones = 0;
            if (stuffed) return;
        }
        _byte = static_cast<std::uint8_t>((_byte >> 1) | (bit << 7));
        if (++_bits < 8) return;
        _bits = 0;
        _frame.push_back(_byte);
        if (_frame.size() > 400) _receiving = false;
    }

    void Parse(std::vector<Packet>& out) const {
        const std::span<const std::uint8_t> body(_frame.data(), _frame.size() - 2);
        const auto sent = static_cast<std::uint16_t>(_frame[_frame.size() - 2] | (_frame[_frame.size() - 1] << 8));
        if (CheckSum(body) != sent) return;
        std::vector<std::string> addresses;
        std::size_t at = 0;
        bool last = false;
        while (!last && at + 7 <= body.size() && addresses.size() < 10) {
            std::string call;
            for (int i = 0; i < 6; ++i) {
                const char c = static_cast<char>(body[at + static_cast<std::size_t>(i)] >> 1);
                if (c > ' ' && c < 127) call += c;
            }
            const int ssid = (body[at + 6] >> 1) & 0x0F;
            if (ssid) call += "-" + std::to_string(ssid);
            last = body[at + 6] & 1;
            at += 7;
            addresses.push_back(call);
        }
        // Then "unnumbered information" with no layer 3, which is all APRS uses.
        if (!last || addresses.size() < 2 || at + 2 > body.size() || body[at] != 0x03 || body[at + 1] != 0xF0) return;
        Packet p;
        p.from = addresses[1];
        for (std::size_t i = 2; i < addresses.size(); ++i) p.via += (i > 2 ? "," : "") + addresses[i];
        for (std::size_t i = at + 2; i < body.size(); ++i) p.info += body[i] >= 32 && body[i] < 127 ? static_cast<char>(body[i]) : ' ';
        p.position = ReadPosition(addresses[0], p.info);
        out.push_back(std::move(p));
    }

    std::vector<float> _taps;
    std::vector<std::complex<float>> _history;
    std::size_t _at = 0;
    int _count = 0;
    std::complex<float> _last{1.0f, 0.0f};
    std::array<std::array<std::complex<float>, kBit>, 2> _window{};
    std::size_t _windowAt = 0;
    float _phase[2] = {0.0f, 0.0f};
    float _clock = 0.0f;
    bool _sliced = false;
    bool _previous = false;
    std::uint8_t _register = 0;
    std::uint8_t _byte = 0;
    int _bits = 0;
    int _ones = 0;
    bool _receiving = false;
    std::vector<std::uint8_t> _frame;
};

} // namespace hl2::aprs
