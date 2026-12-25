#pragma once

#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <span>
#include <string>
#include <vector>

#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF
#include "hl2/rx888/ddc.hpp"              // DesignLowPass

// ACARS (aircraft text messages on VHF) receive, written for this program (2026-12-22). Takes 192 kHz I/Q tuned to the channel:
// AM carrying 2400 bit/s MSK, where a 1200 Hz half-wave means the bit changed and a 2400 Hz wave means it did not. Messages with a
// wrong check sum are dropped.
namespace hl2::acars {

struct Message {
    std::string aircraft;   // registration
    std::string label;      // what kind of message
    std::string text;       // for downlinks this starts with the message number and flight
};

/// The ACARS check sum (CRC-16, Kermit) over the characters after SOH up to and including ETX / ETB, as sent with their parity bits.
[[nodiscard]] inline std::uint16_t CheckSum(std::span<const std::uint8_t> bytes) {
    std::uint16_t crc = 0;
    for (const std::uint8_t byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = static_cast<std::uint16_t>((crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1);
    }
    return crc;
}

class Decoder {
public:
    Decoder()
        : _channelTaps(hl2::rx888::DesignLowPass(192000.0, 5000.0, 12000.0, 50.0)), _channel(_channelTaps.size() * 2),
          _toneTaps(hl2::rx888::DesignLowPass(48000.0, 1100.0, 2600.0, 40.0)), _tone(_toneTaps.size() * 2) {}

    void Feed(std::span<const hl2::protocol2::IqSampleF> samples, std::vector<Message>& out) {
        const std::size_t n = _channelTaps.size();
        for (const auto& s : samples) {
            _channel[_at] = _channel[_at + n] = {s.i, s.q};
            _at = (_at + 1) % n;
            if (++_count < 4) continue;
            _count = 0;
            std::complex<float> sum{};
            const std::complex<float>* h = &_channel[_at];
            for (std::size_t t = 0; t < n; ++t) sum += _channelTaps[t] * h[t];
            Audio(std::abs(sum), out);   // 48 kHz from here
        }
    }

private:
    void Audio(float envelope, std::vector<Message>& out) {
        _carrier += (envelope - _carrier) * 0.002f;
        // Move 1800 Hz (half way between the two tones) to zero, then the tones are -600 and +600 Hz.
        _oscillator += 2.0f * std::numbers::pi_v<float> * 1800.0f / 48000.0f;
        if (_oscillator > 2.0f * std::numbers::pi_v<float>) _oscillator -= 2.0f * std::numbers::pi_v<float>;
        const std::size_t n = _toneTaps.size();
        _tone[_toneAt] = _tone[_toneAt + n] = (envelope - _carrier) * std::polar(1.0f, -_oscillator);
        _toneAt = (_toneAt + 1) % n;
        std::complex<float> sum{};
        const std::complex<float>* h = &_tone[_toneAt];
        for (std::size_t t = 0; t < n; ++t) sum += _toneTaps[t] * h[t];
        const std::complex<float> turn = sum * std::conj(_last);
        _last = sum;
        const bool same = std::arg(turn) > 0.0f;

        const float before = _clock;
        _clock += 2400.0f / 48000.0f;
        if (same != _sliced) {
            _sliced = same;
            _clock += (_clock < 0.5f ? -_clock : 1.0f - _clock) * 0.2f;
        }
        if (before < 0.5f && _clock >= 0.5f) {
            if (!same) _bit = !_bit;
            Bit(_bit ? 1 : 0, out);
        }
        if (_clock >= 1.0f) _clock -= 1.0f;
    }

    void Bit(int bit, std::vector<Message>& out) {
        _register = (_register >> 1) | (static_cast<std::uint32_t>(bit) << 23);   // characters arrive lowest bit first
        constexpr std::uint32_t kSync = 0x011616;                                  // SYN SYN SOH
        if (!_receiving) {
            if (_register == kSync || _register == (~kSync & 0xFFFFFFu)) {
                _inverted = _register != kSync;   // the first bit's sense cannot be known: the sync word tells
                _receiving = true;
                _bits = 0;
                _bytes.clear();
                _end = 0;
            }
            return;
        }
        if (++_bits < 8) return;
        _bits = 0;
        auto byte = static_cast<std::uint8_t>(_register >> 16);
        if (_inverted) byte = static_cast<std::uint8_t>(~byte);
        _bytes.push_back(byte);
        const int c = byte & 0x7F;
        if (!_end && (c == 0x03 || c == 0x17) && _bytes.size() >= 12) _end = _bytes.size();
        if (_end && _bytes.size() == _end + 2) {
            if (CheckSum(_bytes) == 0) Parse(out);
            _receiving = false;
        } else if (_bytes.size() > 240) {
            _receiving = false;
        }
    }

    void Parse(std::vector<Message>& out) const {
        const auto text = [this](std::size_t from, std::size_t to) {
            std::string s;
            for (std::size_t i = from; i < to && i < _bytes.size(); ++i) {
                const char c = static_cast<char>(_bytes[i] & 0x7F);
                s += c >= 32 && c < 127 ? c : ' ';
            }
            return s;
        };
        Message m;
        m.aircraft = text(1, 8);       // after the mode character
        m.aircraft.erase(0, m.aircraft.find_first_not_of(". "));
        m.label = text(9, 11);         // after the acknowledgement character
        if (_end > 13 && (_bytes[12] & 0x7F) == 0x02) m.text = text(13, _end - 1);   // after the block number and STX
        out.push_back(std::move(m));
    }

    std::vector<float> _channelTaps;
    std::vector<std::complex<float>> _channel;
    std::vector<float> _toneTaps;
    std::vector<std::complex<float>> _tone;
    std::size_t _at = 0;
    std::size_t _toneAt = 0;
    int _count = 0;
    float _carrier = 0.0f;
    float _oscillator = 0.0f;
    std::complex<float> _last{1.0f, 0.0f};
    float _clock = 0.0f;
    bool _sliced = false;
    bool _bit = false;
    std::uint32_t _register = 0;
    bool _receiving = false;
    bool _inverted = false;
    int _bits = 0;
    std::size_t _end = 0;
    std::vector<std::uint8_t> _bytes;
};

} // namespace hl2::acars
