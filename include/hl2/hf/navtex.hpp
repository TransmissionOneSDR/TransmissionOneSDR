#pragma once

#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numbers>
#include <span>
#include <string>
#include <vector>

// NAVTEX (SITOR-B, CCIR 476): the coast stations' navigation and weather warnings. 100 baud FSK, 170 Hz apart, heard as two tones in
// the receiver's audio. Every character is sent twice, the second time five character places later.
namespace hl2::hf {

namespace ccir476 {

constexpr std::uint8_t kAlpha = 0x0f;   // phasing, in the repeat places
constexpr std::uint8_t kRep = 0x66;     // phasing, in the first-sending places
constexpr std::uint8_t kBeta = 0x33;
constexpr std::uint8_t kLetters = 0x5a;
constexpr std::uint8_t kFigures = 0x36;

struct Code {
    std::uint8_t bits;
    char letter;
    char figure;
};
/// All 35 seven-bit codes with four ones. 0 means nothing is printed.
constexpr std::array<Code, 35> kCodes{{
    {0x47, 'A', '-'}, {0x72, 'B', '?'}, {0x1d, 'C', ':'}, {0x53, 'D', '$'},  {0x56, 'E', '3'},  {0x1b, 'F', '!'},  {0x35, 'G', '&'},
    {0x69, 'H', '#'}, {0x4d, 'I', '8'}, {0x17, 'J', '\''}, {0x1e, 'K', '('}, {0x65, 'L', ')'},  {0x39, 'M', '.'},  {0x59, 'N', ','},
    {0x71, 'O', '9'}, {0x2d, 'P', '0'}, {0x2e, 'Q', '1'}, {0x55, 'R', '4'},  {0x4b, 'S', 0},    {0x74, 'T', '5'},  {0x4e, 'U', '7'},
    {0x3c, 'V', '='}, {0x27, 'W', '2'}, {0x3a, 'X', '/'}, {0x2b, 'Y', '6'},  {0x63, 'Z', '+'},  {0x78, 0, 0},      {0x6c, '\n', '\n'},
    {0x5c, ' ', ' '}, {0x6a, 0, 0},     {kLetters, 0, 0}, {kFigures, 0, 0},  {kAlpha, 0, 0},    {kBeta, 0, 0},     {kRep, 0, 0}}};

} // namespace ccir476

class NavtexDecoder {
public:
    /// `centreHz`: the audio pitch half way between the two tones.
    explicit NavtexDecoder(double sampleRate = 48000.0, double centreHz = 1000.0)
        : _perBit(sampleRate / 100.0), _markStep(2.0 * std::numbers::pi * (centreHz + 85.0) / sampleRate),
          _spaceStep(2.0 * std::numbers::pi * (centreHz - 85.0) / sampleRate), _mark(static_cast<std::size_t>(_perBit)),
          _space(static_cast<std::size_t>(_perBit)) {}

    /// Appends whatever text the audio completes.
    void Process(std::span<const float> audio, std::string& text) {
        for (const float sample : audio) {
            _markAngle = std::fmod(_markAngle + _markStep, 2.0 * std::numbers::pi);
            _spaceAngle = std::fmod(_spaceAngle + _spaceStep, 2.0 * std::numbers::pi);
            const double m = Slide(_mark, _markSum, sample, _markAngle);
            const double s = Slide(_space, _spaceSum, sample, _spaceAngle);
            _at = (_at + 1) % _mark.size();
            const float value = static_cast<float>((m - s) / (m + s + 1e-9));
            // A change of tone crosses zero half a bit before the best moment to read the bit: pull the bit clock towards that.
            if ((value > 0.0f) != (_last > 0.0f)) _clock += 0.08 * (_perBit / 2.0 - _clock);
            _last = value;
            _clock += 1.0;
            if (_clock >= _perBit) {
                _clock -= _perBit;
                Bit(value, text);
            }
        }
    }

    [[nodiscard]] bool Locked() const { return _locked; }

private:
    using Soft = std::array<float, 7>;

    double Slide(std::vector<std::complex<double>>& ring, std::complex<double>& sum, float sample, double angle) {
        const std::complex<double> now = static_cast<double>(sample) * std::complex<double>(std::cos(angle), -std::sin(angle));
        sum += now - ring[_at];
        ring[_at] = now;
        return std::abs(sum);
    }

    static std::uint8_t Hard(const Soft& soft, float sign) {
        std::uint8_t code = 0;
        for (int n = 0; n < 7; ++n)
            if (sign * soft[static_cast<std::size_t>(n)] > 0.0f) code |= static_cast<std::uint8_t>(1u << n);   // sent lowest bit first
        return code;
    }

    void Bit(float value, std::string& text) {
        _window.erase(_window.begin());
        _window.push_back(value);
        if (!_locked) {   // hunt for the phasing pattern, either way up: rep, alpha, rep, alpha
            for (const float sign : {1.0f, -1.0f}) {
                bool found = true;
                for (int c = 0; c < 4 && found; ++c) found = Hard(Chunk(c), sign) == (c % 2 == 0 ? ccir476::kRep : ccir476::kAlpha);
                if (!found) continue;
                _locked = true;
                _sign = sign;
                _slot = 4;
                _bits = 0;
                _bad = 0;
                _figures = false;
                _slots.fill(Soft{});
                for (int c = 0; c < 4; ++c) _slots[static_cast<std::size_t>(c)] = Scaled(Chunk(c));
                return;
            }
            return;
        }
        if (++_bits < 7) return;
        _bits = 0;
        const Soft now = Scaled(Chunk(3));
        _slots[_slot % _slots.size()] = now;
        const bool repeat = _slot % 2 == 1;
        if (repeat && _slot >= 5) Character(_slots[(_slot - 5) % _slots.size()], now, text);
        ++_slot;
    }

    [[nodiscard]] Soft Chunk(int which) const {
        Soft soft{};
        for (std::size_t n = 0; n < 7; ++n) soft[n] = _window[static_cast<std::size_t>(which) * 7 + n];
        return soft;
    }
    [[nodiscard]] Soft Scaled(Soft soft) const {
        for (float& v : soft) v *= _sign;
        return soft;
    }

    void Character(const Soft& first, const Soft& again, std::string& text) {
        if (Hard(first, 1.0f) == ccir476::kRep) return;   // still phasing
        const auto ones = [](std::uint8_t code) {
            int n = 0;
            for (; code; code >>= 1) n += code & 1;
            return n;
        };
        const bool sound = ones(Hard(first, 1.0f)) == 4 || ones(Hard(again, 1.0f)) == 4;
        _bad = sound ? std::max(0, _bad - 1) : _bad + 2;
        if (_bad > 12) {   // gone: hunt again
            _locked = false;
            return;
        }
        const ccir476::Code* best = nullptr;
        float bestScore = -1e9f;
        for (const ccir476::Code& code : ccir476::kCodes) {
            float score = 0.0f;
            for (std::size_t n = 0; n < 7; ++n) score += (first[n] + again[n]) * ((code.bits >> n) & 1 ? 1.0f : -1.0f);
            if (score > bestScore) {
                bestScore = score;
                best = &code;
            }
        }
        if (best->bits == ccir476::kLetters) _figures = false;
        else if (best->bits == ccir476::kFigures) _figures = true;
        else if (const char c = _figures ? best->figure : best->letter) text += sound ? c : '*';
    }

    double _perBit;
    double _markStep, _spaceStep;
    double _markAngle = 0.0, _spaceAngle = 0.0;
    std::vector<std::complex<double>> _mark, _space;
    std::complex<double> _markSum{}, _spaceSum{};
    std::size_t _at = 0;
    float _last = 0.0f;
    double _clock = 0.0;
    std::vector<float> _window = std::vector<float>(28, 0.0f);
    bool _locked = false;
    float _sign = 1.0f;
    std::size_t _slot = 0;
    int _bits = 0;
    int _bad = 0;
    bool _figures = false;
    std::array<Soft, 8> _slots{};
};

} // namespace hl2::hf
