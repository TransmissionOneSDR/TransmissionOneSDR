#pragma once

#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <numbers>
#include <string>
#include <vector>

#include "hl2/rx888/ddc.hpp"   // DesignLowPass

// RDS: the station name and radio text that FM broadcasters send on a 57 kHz subcarrier, written for this program (2026-12-22).
// Takes the FM demodulator's output at 192 kHz. A group is used only when all four of its blocks check, so weak stations may show
// nothing rather than rubbish. No error correction.
namespace hl2::rds {

struct Station {
    std::uint16_t id = 0;   // PI code; 0 = nothing heard
    std::string name;       // 8 characters when complete
    std::string text;
};

/// The 10 check bits of a block, before its offset word is added.
[[nodiscard]] inline std::uint16_t CheckBits(std::uint16_t data) {
    std::uint32_t r = static_cast<std::uint32_t>(data) << 10;
    for (int bit = 25; bit >= 10; --bit)
        if (r & (1u << bit)) r ^= 0x5B9u << (bit - 10);
    return static_cast<std::uint16_t>(r & 0x3FF);
}

class Decoder {
public:
    Decoder() : _taps(hl2::rx888::DesignLowPass(192000.0, 3000.0, 15000.0, 50.0)), _history(_taps.size() * 2) {}

    void Process(float mpx) {
        _oscillator += 2.0 * std::numbers::pi * 57000.0 / 192000.0;
        if (_oscillator > 2.0 * std::numbers::pi) _oscillator -= 2.0 * std::numbers::pi;
        const std::size_t n = _taps.size();
        _history[_at] = _history[_at + n] = mpx * std::polar(1.0f, static_cast<float>(-_oscillator));
        _at = (_at + 1) % n;
        if (++_count < 8) return;
        _count = 0;
        std::complex<float> sum{};
        const std::complex<float>* h = &_history[_at];
        for (std::size_t t = 0; t < n; ++t) sum += _taps[t] * h[t];
        Baseband(sum);   // 24 kHz from here
    }

    [[nodiscard]] Station Snapshot() const {
        std::lock_guard lock(_mutex);
        return _station;
    }

    void Reset() {   // after a retune
        std::lock_guard lock(_mutex);
        Clear();
    }

    /// One received bit (also used by Process).
    void Bit(int bit) {
        for (int k = 0; k < 4; ++k) {   // a 104-bit shift register, newest bit in block 3
            const int carry = k < 3 ? static_cast<int>(_blocks[k + 1] >> 25) & 1 : bit;
            _blocks[k] = ((_blocks[k] << 1) | static_cast<std::uint32_t>(carry)) & 0x3FFFFFFu;
        }
        if (Checks(0, 0x0FC) && Checks(1, 0x198) && (Checks(2, 0x168) || Checks(2, 0x350)) && Checks(3, 0x1B4)) Group();
    }

private:
    [[nodiscard]] bool Checks(int block, std::uint16_t offset) const {
        return (CheckBits(static_cast<std::uint16_t>(_blocks[block] >> 10)) ^ offset) == (_blocks[block] & 0x3FF);
    }

    void Baseband(std::complex<float> x) {
        // Carrier: a Costas loop turns the two-phase signal onto the real axis (either way up; the data is differential).
        x *= std::polar(1.0f, -_phase);
        _power += (std::norm(x) - _power) * 0.001f;
        const float error = _power > 0.0f ? (x.real() * x.imag()) / _power : 0.0f;
        _phase += 0.01f * std::fmax(-1.0f, std::fmin(1.0f, error));

        // Matched filter: each bit is one polarity for half its time and the other for the rest.
        constexpr float kPerBit = 24000.0f / 1187.5f;
        _line[_lineAt] = x.real();
        _lineAt = (_lineAt + 1) % kLine;
        float y = 0.0f;
        for (int k = 0; k < 20; ++k) y += (k < 10 ? 1.0f : -1.0f) * _line[(_lineAt + kLine - 20 + k) % kLine];

        // Timing: sample once a bit, nudged towards where the filter's output peaks.
        _clock += 1.0f;
        if (!_waiting && _clock >= kPerBit - 3.0f) {
            _early = std::abs(y);
            _waiting = true;
        }
        if (_waiting && !_taken && _clock >= kPerBit) {
            _value = y;
            _taken = true;
        }
        if (_taken && _clock >= kPerBit + 3.0f) {
            const float late = std::abs(y);
            _clock -= kPerBit;
            if (late > _early) _clock -= 0.3f;
            else _clock += 0.3f;
            _waiting = _taken = false;
            const bool sign = _value > 0.0f;
            Bit(sign != _sign ? 1 : 0);
            _sign = sign;
        }
    }

    void Group() {
        const auto a = static_cast<std::uint16_t>(_blocks[0] >> 10);
        const auto b = static_cast<std::uint16_t>(_blocks[1] >> 10);
        const auto c = static_cast<std::uint16_t>(_blocks[2] >> 10);
        const auto d = static_cast<std::uint16_t>(_blocks[3] >> 10);
        std::lock_guard lock(_mutex);
        if (a != _station.id) Clear();
        _station.id = a;
        const int type = b >> 12;
        const bool versionB = (b >> 11) & 1;
        const auto printable = [](int ch) { return ch >= 32 && ch < 127 ? static_cast<char>(ch) : ' '; };
        if (type == 0) {
            const int at = (b & 3) * 2;
            _name[static_cast<std::size_t>(at)] = printable(d >> 8);
            _name[static_cast<std::size_t>(at) + 1] = printable(d & 0xFF);
            _nameSeen |= 1 << (b & 3);
            if (_nameSeen == 15) _station.name = _name;
        } else if (type == 2) {
            const int flag = (b >> 4) & 1;
            if (flag != _textFlag) _text.assign(64, ' '), _textFlag = flag;
            const int count = versionB ? 2 : 4;
            const int chars[4] = {versionB ? d >> 8 : c >> 8, versionB ? d & 0xFF : c & 0xFF, d >> 8, d & 0xFF};
            for (int k = 0; k < count; ++k) {
                const std::size_t at = static_cast<std::size_t>((b & 15) * count + k);
                _text[at] = chars[k] == 0x0D ? '\r' : printable(chars[k]);
            }
            std::string text = _text.substr(0, _text.find('\r'));
            while (!text.empty() && text.back() == ' ') text.pop_back();
            _station.text = text;
        }
    }

    void Clear() {
        _station = {};
        _name.assign(8, ' ');
        _nameSeen = 0;
        _text.assign(64, ' ');
        _textFlag = -1;
    }

    static constexpr int kLine = 32;
    std::vector<float> _taps;
    std::vector<std::complex<float>> _history;
    std::size_t _at = 0;
    int _count = 0;
    double _oscillator = 0.0;
    float _phase = 0.0f;
    float _power = 0.0f;
    float _line[kLine] = {};
    int _lineAt = 0;
    float _clock = 0.0f;
    float _early = 0.0f;
    float _value = 0.0f;
    bool _waiting = false;
    bool _taken = false;
    bool _sign = false;
    std::uint32_t _blocks[4] = {};

    mutable std::mutex _mutex;
    Station _station;
    std::string _name = std::string(8, ' ');
    int _nameSeen = 0;
    std::string _text = std::string(64, ' ');
    int _textFlag = -1;
};

} // namespace hl2::rds
