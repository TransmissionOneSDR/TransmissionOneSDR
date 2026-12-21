#include "hl2/cw/cw_decoder.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <numbers>

namespace hl2::cw {

namespace {
struct MorseEntry {
    const char* pattern;
    const char* text;
};
constexpr MorseEntry kTable[] = {
    {".-", "A"},      {"-...", "B"},    {"-.-.", "C"},    {"-..", "D"},     {".", "E"},       {"..-.", "F"},    {"--.", "G"},
    {"....", "H"},    {"..", "I"},      {".---", "J"},    {"-.-", "K"},     {".-..", "L"},    {"--", "M"},      {"-.", "N"},
    {"---", "O"},     {".--.", "P"},    {"--.-", "Q"},    {".-.", "R"},     {"...", "S"},     {"-", "T"},       {"..-", "U"},
    {"...-", "V"},    {".--", "W"},     {"-..-", "X"},    {"-.--", "Y"},    {"--..", "Z"},
    {"-----", "0"},   {".----", "1"},   {"..---", "2"},   {"...--", "3"},   {"....-", "4"},   {".....", "5"},   {"-....", "6"},
    {"--...", "7"},   {"---..", "8"},   {"----.", "9"},
    {".-.-.-", "."},  {"--..--", ","},  {"..--..", "?"},  {".----.", "'"},  {"-.-.--", "!"},  {"-..-.", "/"},   {"-.--.", "("},
    {"-.--.-", ")"},  {"---...", ":"},  {"-.-.-.", ";"},  {"-...-", "="},   {".-.-.", "+"},   {"-....-", "-"},  {"..--.-", "_"},
    {".-..-.", "\""}, {".--.-.", "@"},
    {"...-.-", "<SK>"}, {"-.-.-", "<KA>"}, {".-...", "<AS>"}, {"...-.", "<VE>"},
};
} // namespace

std::string CwDecoder::Lookup(const std::string& pattern) {
    for (const auto& entry : kTable) {
        if (pattern == entry.pattern) return entry.text;
    }
    return {};
}

std::string CwDecoder::PatternOf(char character) {
    const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    for (const auto& entry : kTable) {
        if (entry.text[0] == upper && entry.text[1] == 0) return entry.pattern;
    }
    return {};
}

CwDecoder::CwDecoder(double sampleRate) {
    _blockSize = std::max(16, static_cast<int>(std::lround(sampleRate * 0.005)));
    _blockMs = 1000.0 * _blockSize / sampleRate;
    for (int k = 0; k < kBins; ++k) {
        const double freq = kLowHz + kStepHz * k;
        _coeff[static_cast<size_t>(k)] = 2.0 * std::cos(2.0 * std::numbers::pi * freq / sampleRate);
    }
    _pending.reserve(static_cast<size_t>(_blockSize) * 2);
}

void CwDecoder::Reset() {
    _smoothed.fill(0.0);
    _pending.clear();
    _bestBin = -1;
    _noise = 0.0;
    _peak = 0.0;
    _keyDown = false;
    _present = false;
    _candidateRun = 0;
    _runMs = 0.0;
    _dotMs = 80.0;
    _marks = 0;
    _learnMin = 1e9;
    _charFlushed = true;
    _wordFlushed = true;
    _symbols.clear();
    _text.clear();
    _snrDb = 0.0;
    _toneHz = 0.0;
}

void CwDecoder::Process(const float* samples, size_t count) {
    size_t i = 0;
    while (i < count) {
        const size_t need = static_cast<size_t>(_blockSize) - _pending.size();
        const size_t take = std::min(need, count - i);
        _pending.insert(_pending.end(), samples + i, samples + i + take);
        i += take;
        if (_pending.size() == static_cast<size_t>(_blockSize)) {
            ProcessBlock(_pending.data());
            _pending.clear();
        }
    }
}

std::string CwDecoder::TakeText() {
    std::string out;
    out.swap(_text);
    return out;
}

double CwDecoder::ToneHz() const { return _toneHz; }
double CwDecoder::Wpm() const { return 1200.0 / _dotMs; }
double CwDecoder::SnrDb() const { return _snrDb; }

void CwDecoder::ProcessBlock(const float* block) {
    std::array<double, kBins> power{};
    const double norm = 1.0 / (static_cast<double>(_blockSize) * _blockSize);
    for (int k = 0; k < kBins; ++k) {
        const double c = _coeff[static_cast<size_t>(k)];
        double s1 = 0.0, s2 = 0.0;
        for (int n = 0; n < _blockSize; ++n) {
            const double s0 = block[n] + c * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        power[static_cast<size_t>(k)] = (s1 * s1 + s2 * s2 - c * s1 * s2) * norm;
    }

    // The tone is the bin with the most energy over the last second or so; a single noise burst cannot move it.
    int best = 0;
    for (int k = 0; k < kBins; ++k) {
        auto& sm = _smoothed[static_cast<size_t>(k)];
        sm = 0.995 * sm + 0.005 * power[static_cast<size_t>(k)];
        if (sm > _smoothed[static_cast<size_t>(best)]) best = k;
    }
    _bestBin = best;

    double noiseSum = 0.0;
    int noiseCount = 0;
    for (int k = 0; k < kBins; ++k) {
        if (std::abs(k - best) > 4) {
            noiseSum += power[static_cast<size_t>(k)];
            ++noiseCount;
        }
    }
    const double noiseNow = noiseCount > 0 ? noiseSum / noiseCount : 0.0;
    _noise = _noise <= 0.0 ? noiseNow : 0.98 * _noise + 0.02 * noiseNow;

    const double sig = power[static_cast<size_t>(best)];
    const double floor = std::max(_noise, 1e-12);
    // On at 6x the surrounding noise power, off again below 2.5x: stops a weak signal flickering at the edge.
    _present = _present ? sig > 2.5 * floor : sig > 6.0 * floor;
    const double amp = std::sqrt(sig);
    _peak = std::max(amp, _peak * 0.999);
    if (!_present && _peak < 1e-9) _peak = 0.0;

    bool raw = _keyDown;
    if (_keyDown) raw = _present && amp > 0.35 * _peak;
    else raw = _present && amp > 0.5 * _peak;

    if (raw != _keyDown) {
        if (++_candidateRun >= 2) {
            OnElement(_keyDown, _runMs);
            _keyDown = raw;
            _runMs = _candidateRun * _blockMs;
            _candidateRun = 0;
        }
    } else {
        _runMs += (_candidateRun + 1) * _blockMs;
        _candidateRun = 0;
    }

    if (_keyDown) {
        _snrDb = 0.9 * _snrDb + 0.1 * 10.0 * std::log10(std::max(sig, 1e-12) / floor);
        _toneHz = kLowHz + kStepHz * best;
    } else {
        // Gaps are decided while they are still running, so the last character of a transmission appears without waiting for more keying.
        if (!_charFlushed && _runMs >= 2.0 * _dotMs) FlushCharacter();
        if (!_wordFlushed && _charFlushed && _runMs >= 5.0 * _dotMs) {
            _text.push_back(' ');
            _wordFlushed = true;
        }
    }
}

void CwDecoder::OnElement(bool keyDown, double ms) {
    if (keyDown) {
        if (ms < 20.0) return;   // a glitch, not an element (20 ms is a dot at 60 WPM)
        if (ms > 12.0 * _dotMs && ms > 900.0) {   // a carrier or a stuck key, not Morse
            _symbols.clear();
            return;
        }
        // The first few elements: the shortest one seen is the best guess at a dot (a dash can look like a dot next to a wrong starting
        // guess), so the speed is taken from that. After that it follows the sender gradually, ignoring in-between lengths.
        if (_marks < 8) {
            _learnMin = std::min(_learnMin, ms);
            _dotMs = std::clamp(_learnMin, 24.0, 240.0);
        }
        const bool dah = ms > 2.0 * _dotMs;
        if (_symbols.size() < kMaxSymbols) _symbols.push_back(ms);   // a real character has at most 8; more is noise, and the buffer must not grow without bound
        if (_marks >= 8 && (dah || ms < 1.4 * _dotMs)) {
            const double target = dah ? ms / 3.0 : ms;
            _dotMs = std::clamp(0.75 * _dotMs + 0.25 * target, 24.0, 240.0);
        }
        ++_marks;
        _charFlushed = false;
        _wordFlushed = false;
    } else {
        if (!_charFlushed && ms >= 2.0 * _dotMs) FlushCharacter();
        if (!_wordFlushed && _charFlushed && ms >= 5.0 * _dotMs) {
            _text.push_back(' ');
            _wordFlushed = true;
        }
    }
}

void CwDecoder::FlushCharacter() {
    if (!_symbols.empty()) {
        // Dots and dashes are told apart now, with the speed as learnt from the whole character, so a first dash is not mistaken for a dot.
        std::string pattern;
        for (const double ms : _symbols) pattern.push_back(ms > 2.0 * _dotMs ? '-' : '.');
        const std::string text = pattern.size() <= 8 ? Lookup(pattern) : std::string();
        _text += text.empty() ? "?" : text;
        if (_text.size() > kMaxPendingText) _text.erase(0, _text.size() - kMaxPendingText);   // nobody is reading: keep only the newest
        _symbols.clear();
    }
    _charFlushed = true;
}

} // namespace hl2::cw
