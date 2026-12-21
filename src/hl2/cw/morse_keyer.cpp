#include "hl2/cw/morse_keyer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "hl2/cw/cw_decoder.hpp"

namespace hl2::cw {

namespace {
struct Prosign {
    const char* name;
    const char* pattern;
};
constexpr Prosign kProsigns[] = {{"AR", ".-.-."}, {"SK", "...-.-"}, {"BT", "-...-"}, {"KN", "-.--."}, {"AS", ".-..."},
                                 {"VE", "...-."}, {"BK", "-...-.-"}, {"KA", "-.-.-"}, {"SN", "...-."}};
} // namespace

std::string MorseKeyer::PatternFor(const std::string& token) {
    if (token.empty()) return {};
    std::string upper;
    for (const char c : token) upper.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    if (upper.size() > 1) {
        for (const auto& p : kProsigns) {
            if (upper == p.name) return p.pattern;
        }
        return {};
    }
    return CwDecoder::PatternOf(upper[0]);
}

MorseKeyer::MorseKeyer(double wpm, int weight, double sampleRate)
    : _rate(sampleRate), _unitSamples(sampleRate * 1.2 / std::clamp(wpm, 5.0, 60.0)), _weight(std::clamp(weight, 30, 70)) {}

void MorseKeyer::Clear() {
    _runs.clear();
    _run = _into = _total = 0;
}

bool MorseKeyer::Load(const std::string& text, double leadInSeconds) {
    Clear();
    // Key-down time is lengthened by `extra` and the gap that follows shortened by the same amount, so the speed does not change.
    const double extra = _unitSamples * (_weight - 50) / 50.0;
    auto addRun = [&](bool on, double samples) {
        const auto n = static_cast<size_t>(std::lround(std::max(0.0, samples)));
        if (n == 0) return;
        if (!_runs.empty() && _runs.back().on == on) _runs.back().samples += n;
        else _runs.push_back({on, n});
    };
    if (leadInSeconds > 0.0) _runs.push_back({false, static_cast<size_t>(std::lround(leadInSeconds * _rate))});   // quiet before the first element
    bool needCharGap = false;   // a character has been sent and the next one must be 3 units after it
    bool needWordGap = false;
    auto sendPattern = [&](const std::string& pattern) {
        if (pattern.empty()) return;
        if (needWordGap) addRun(false, 7 * _unitSamples - extra);   // the last element of the character before was lengthened by `extra`
        else if (needCharGap) addRun(false, 3 * _unitSamples - extra);
        needWordGap = needCharGap = false;
        for (size_t i = 0; i < pattern.size(); ++i) {
            addRun(true, (pattern[i] == '-' ? 3.0 : 1.0) * _unitSamples + extra);
            if (i + 1 < pattern.size()) addRun(false, _unitSamples - extra);
        }
        needCharGap = true;
    };
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '<') {
            const size_t close = text.find('>', i);
            if (close != std::string::npos) {
                sendPattern(PatternFor(text.substr(i + 1, close - i - 1)));
                i = close;
                continue;
            }
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (needCharGap) needWordGap = true;
            continue;
        }
        sendPattern(PatternFor(std::string(1, c)));
    }
    // The key-down time of the last element was lengthened but no gap follows it; that is fine, the transmitter drops after it.
    for (const auto& r : _runs) _total += r.samples;
    const bool anyKey = std::any_of(_runs.begin(), _runs.end(), [](const Run& r) { return r.on; });
    if (!anyKey) Clear();
    return anyKey;
}

void MorseKeyer::NextKeys(uint8_t* out, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (_run >= _runs.size()) {
            out[i] = 0;
            continue;
        }
        out[i] = _runs[_run].on ? 1 : 0;
        if (++_into >= _runs[_run].samples) {
            ++_run;
            _into = 0;
        }
    }
}

double MorseKeyer::DurationSeconds() const {
    return static_cast<double>(_total) / _rate;
}

} // namespace hl2::cw
