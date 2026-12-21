#include "hl2/textmodes/text_modulators.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <numbers>

#include "hl2/textmodes/psk31_decoder.hpp"
#include "hl2/textmodes/rtty_decoder.hpp"

namespace hl2::textmodes {

namespace {

constexpr float kPeak = 0.9f;
constexpr int kLettersShift = 31;
constexpr int kFiguresShift = 27;

} // namespace

bool BaudotCodeFor(char c, int& code, bool& figures) {
    if (c == ' ' || c == '\r' || c == '\n') {
        code = c == ' ' ? 4 : (c == '\r' ? 8 : 2);
        figures = false;
        return true;
    }
    for (int set = 0; set < 2; ++set) {
        for (int k = 1; k < 32; ++k) {
            if (k == 2 || k == 4 || k == 8) continue; // LF, space, CR: handled above
            if (RttyDecoder::Baudot(k, set == 1) == c) {
                code = k;
                figures = set == 1;
                return true;
            }
        }
    }
    return false;
}

// ---- RTTY ----

RttyStreamModulator::RttyStreamModulator(double markHz, double shiftHz, double baud, bool reverse, double sampleRate)
    : _mark(markHz), _space(reverse ? markHz - shiftHz : markHz + shiftHz), _rate(sampleRate), _unitSamples(baud > 0.0 ? sampleRate / (2.0 * baud) : 0.0) {}

void RttyStreamModulator::Code(int code) {
    _units.insert(_units.end(), 2, 0);                                  // start bit
    for (int b = 0; b < 5; ++b) _units.insert(_units.end(), 2, (code >> b) & 1);
    _units.insert(_units.end(), 3, 1);                                  // 1.5 stop bits
}

void RttyStreamModulator::Push(const std::string& text) {
    const auto sendChar = [this](char c) {
        int code = 0;
        bool fig = false;
        if (!BaudotCodeFor(c, code, fig)) return;
        const bool inBoth = c == ' ' || c == '\r' || c == '\n';
        if (inBoth) fig = _figures; // the same code in both sets: no shift needed
        if (_first || fig != _figures) {
            Code(fig ? kFiguresShift : kLettersShift);
            _figures = fig;
            _first = false;
        }
        Code(code);
    };
    for (char raw : text) {
        const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
        if (c == '\n') {
            sendChar('\r');
            sendChar('\n');
        } else {
            sendChar(c);
        }
    }
}

void RttyStreamModulator::Emit(std::vector<float>& out) {
    if (_remaining == 0) {
        _level = 1; // idle: mark
        _busy = !_units.empty();
        if (_busy) {
            _level = _units.front();
            _units.pop_front();
        }
        _owed += _unitSamples;
        _remaining = static_cast<std::size_t>(_owed);
        _owed -= static_cast<double>(_remaining);
        if (_remaining == 0) return; // a unit shorter than a sample (absurd baud): skip it
    }
    out.push_back(kPeak * static_cast<float>(std::sin(_phase)));
    _phase += 2.0 * std::numbers::pi * (_level ? _mark : _space) / _rate;
    if (_phase > 2.0 * std::numbers::pi) _phase -= 2.0 * std::numbers::pi;
    --_remaining;
}

std::vector<float> RttyStreamModulator::Render(std::size_t samples) {
    std::vector<float> out;
    out.reserve(samples);
    if (_unitSamples < 1.0) {
        out.assign(samples, 0.0f);
        return out;
    }
    while (out.size() < samples) Emit(out);
    return out;
}

std::vector<float> RttyStreamModulator::Flush() {
    std::vector<float> out;
    if (_unitSamples < 1.0) return out;
    while (Pending()) Emit(out);
    const auto tail = Render(static_cast<std::size_t>(0.3 * _rate));
    out.insert(out.end(), tail.begin(), tail.end());
    return out;
}

std::vector<float> GenerateRttyAudio(const std::string& text, double markHz, double shiftHz, double baud, bool reverse,
                                     double sampleRate) {
    if (baud <= 0.0 || sampleRate <= 0.0) return {};
    RttyStreamModulator modulator(markHz, shiftHz, baud, reverse, sampleRate);
    std::vector<float> out = modulator.Render(static_cast<std::size_t>(0.3 * sampleRate)); // idle mark ahead
    modulator.Push(text);
    const auto body = modulator.Flush();
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

// ---- PSK31 / PSK63 ----

Psk31StreamModulator::Psk31StreamModulator(double carrierHz, double sampleRate, double baud, bool qpsk)
    : _carrier(carrierHz), _rate(sampleRate), _symbolSamples(baud > 0.0 ? sampleRate / baud : 0.0), _qpsk(qpsk) {}

void Psk31StreamModulator::Push(const std::string& text) {
    for (char raw : text) {
        const char c = raw == '\n' ? '\r' : raw;
        const std::string code = Psk31Decoder::VaricodeOf(c);
        if (code.empty()) continue;
        _bits.insert(_bits.end(), code.begin(), code.end());
        _bits.push_back('0');
        _bits.push_back('0');
    }
}

void Psk31StreamModulator::NextSymbol() {
    char bit = '0'; // nothing queued: idle reversals
    if (!_bits.empty()) {
        bit = _bits.front();
        _bits.pop_front();
    }
    _prev = _next;
    if (_qpsk) {
        // Through the K = 5 convolutional encoder (polynomials 0x17 and 0x19, the first one the high bit), then the coded pair sets the
        // phase shift: 0 -> 180, 1 -> 90, 2 -> 0, 3 -> 270 degrees.
        _shreg = ((_shreg << 1) | (bit == '1' ? 1 : 0)) & 0x1F;
        const auto parity = [](int v) {
            v ^= v >> 4;
            v ^= v >> 2;
            v ^= v >> 1;
            return v & 1;
        };
        const int pair = (parity(_shreg & 0x17) << 1) | parity(_shreg & 0x19);
        static const double kShiftDegrees[4] = {180.0, 90.0, 0.0, 270.0};
        _next = _prev * std::polar(1.0, kShiftDegrees[pair] * std::numbers::pi / 180.0);
    } else {
        _next = bit == '0' ? -_prev : _prev;
    }
    _owed += _symbolSamples;
    _symLen = static_cast<std::size_t>(_owed);
    _owed -= static_cast<double>(_symLen);
    _symPos = 0;
}

void Psk31StreamModulator::Emit(std::vector<float>& out) {
    while (_symPos >= _symLen) NextSymbol();
    const double t = static_cast<double>(_symPos) / static_cast<double>(_symLen);
    // Raised cosine from the old phase to the new one: a reversal passes through zero amplitude half way.
    const double c = std::cos(std::numbers::pi * t);
    const std::complex<double> v = 0.5 * (1.0 + c) * _prev + 0.5 * (1.0 - c) * _next;
    out.push_back(kPeak * static_cast<float>(v.real() * std::sin(_phase) + v.imag() * std::cos(_phase)));
    _phase += 2.0 * std::numbers::pi * _carrier / _rate;
    if (_phase > 2.0 * std::numbers::pi) _phase -= 2.0 * std::numbers::pi;
    ++_symPos;
}

std::vector<float> Psk31StreamModulator::Render(std::size_t samples) {
    std::vector<float> out;
    out.reserve(samples);
    if (_symbolSamples < 2.0) {
        out.assign(samples, 0.0f);
        return out;
    }
    while (out.size() < samples) Emit(out);
    return out;
}

std::vector<float> Psk31StreamModulator::Flush() {
    std::vector<float> out;
    if (_symbolSamples < 2.0) return out;
    _bits.insert(_bits.end(), _qpsk ? 40 : 8, '0'); // keeps the last character's timing clean for the receiver (QPSK: the decoder is 24 symbols late)
    _bits.insert(_bits.end(), 16, '1');  // then a steady carrier
    while (!_bits.empty() || _symPos < _symLen) Emit(out);
    return out;
}

std::vector<float> GeneratePsk31Audio(const std::string& text, double carrierHz, double sampleRate, double baud, bool qpsk) {
    if (sampleRate <= 0.0 || baud <= 0.0) return {};
    Psk31StreamModulator modulator(carrierHz, sampleRate, baud, qpsk);
    // Idle reversals first so a receiver can find the symbol timing: about 3.2 s at PSK31, 200 symbols (a shorter time) at the faster rates.
    const std::size_t idleSymbols = std::min<std::size_t>(200, static_cast<std::size_t>(3.2 * baud));
    std::vector<float> out = modulator.Render(idleSymbols * static_cast<std::size_t>(sampleRate / baud));
    modulator.Push(text);
    const auto body = modulator.Flush();
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

bool PskVariantOf(int modeCode, PskVariant& out) {
    switch (modeCode) {
    case 2: out = {31.25, false, "PSK31"}; return true;
    case 3: out = {62.5, false, "PSK63"}; return true;
    case 4: out = {125.0, false, "PSK125"}; return true;
    case 5: out = {250.0, false, "PSK250"}; return true;
    case 6: out = {500.0, false, "PSK500"}; return true;
    case 7: out = {31.25, true, "QPSK31"}; return true;
    default: return false;
    }
}

// ---- macros ----

const char* DefaultMacroLabel(int index) {
    static const char* const kLabels[6] = {"CQ", "Answer", "Exchange", "Thanks", "73", "Over"};
    return index >= 0 && index < 6 ? kLabels[index] : "";
}

const char* DefaultMacroText(int index) {
    static const char* const kTexts[6] = {
        "CQ CQ CQ DE <MYCALL> <MYCALL> <MYCALL> PSE K",
        "<THEIRCALL> <THEIRCALL> DE <MYCALL> <MYCALL> K",
        "<THEIRCALL> DE <MYCALL> UR RST <RST> <RST> NAME <MYNAME> <MYNAME> QTH <MYQTH> <MYQTH> HW? <THEIRCALL> DE <MYCALL> KN",
        "<THEIRCALL> TNX FER QSO ES 73 DE <MYCALL> SK",
        "73 DE <MYCALL> SK",
        "<THEIRCALL> DE <MYCALL> KN"};
    return index >= 0 && index < 6 ? kTexts[index] : "";
}

std::string ExpandMacro(const std::string& text, const std::map<std::string, std::string>& values) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '<') {
            const std::size_t close = text.find('>', i + 1);
            if (close != std::string::npos && close > i + 1 && close - i <= 24) {
                std::string name = text.substr(i + 1, close - i - 1);
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                const auto it = values.find(name);
                if (it != values.end()) {
                    out += it->second;
                    i = close;
                    continue;
                }
            }
        }
        out.push_back(text[i]);
    }
    return out;
}

} // namespace hl2::textmodes
