#include "hl2/textmodes/rtty_decoder.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::textmodes {

namespace {

constexpr char kLetters[32] = {0,   'E', '\n', 'A', ' ', 'S', 'I', 'U', '\r', 'D', 'R', 'J', 'N', 'F', 'C', 'K',
                               'T', 'Z', 'L',  'W', 'H', 'Y', 'P', 'Q', 'O',  'B', 'G', 0,   'M', 'X', 'V', 0};
constexpr char kFigures[32] = {0,   '3', '\n', '-', ' ', '\'', '8', '7', '\r', '$', '4', 0,   ',', '!', ':', '(',
                               '5', '"', ')',  '2', '#', '6',  '0', '1', '9',  '?', '&', 0,   '.', '/', ';', 0};

constexpr double kHysteresis = 0.1;       // of the normalised decision, either side of zero
constexpr double kMinMarkBits = 1.2;     // mark needed ahead of a start edge, in bit times
constexpr double kSampleAt = 0.375;       // fraction of a bit after the start crossing at which bit k is read (see header remarks)

} // namespace

char RttyDecoder::Baudot(int code, bool figures) {
    if (code < 0 || code > 31) return 0;
    return figures ? kFigures[code] : kLetters[code];
}

RttyDecoder::RttyDecoder(double sampleRate) : _fs(sampleRate) {
    _scan.assign(static_cast<size_t>(sampleRate), 0.0f);
    Retune();
}

void RttyDecoder::Configure(double markHz, double shiftHz, double baud, bool reverse) {
    _markHz = markHz;
    _shiftHz = shiftHz;
    _baud = baud;
    _reverse = reverse;
    Retune();
}

void RttyDecoder::Retune() {
    // A zero, negative or NaN baud (a damaged setting) would make the window size infinite and the ring allocation enormous.
    if (!(_baud >= 10.0 && _baud <= 1000.0)) _baud = 45.45;
    _window = std::max(8, static_cast<int>(std::lround(_fs / _baud)));
    const double spaceHz = _reverse ? _markHz - _shiftHz : _markHz + _shiftHz;
    _markStep = std::polar(1.0, -2.0 * std::numbers::pi * _markHz / _fs);
    _spaceStep = std::polar(1.0, -2.0 * std::numbers::pi * spaceHz / _fs);
    _markPhase = {1.0, 0.0};
    _spacePhase = {1.0, 0.0};
    _markRing.assign(static_cast<size_t>(_window), {0.0f, 0.0f});
    _spaceRing.assign(static_cast<size_t>(_window), {0.0f, 0.0f});
    _markSum = {0.0, 0.0};
    _spaceSum = {0.0, 0.0};
    _ringPos = 0;
    _floor = 1e-9;
    _ratio = 1.0;
    _present = false;
    _lineMark = true;
    _markRun = 0;
    _armed = false;
    _inChar = false;
}

void RttyDecoder::Reset() {
    Retune();
    _text.clear();
    _figures = false;
    _snrDb = 0.0;
    _sampleIndex = 0;
    _lastScanSample = 0;
    _lastSignalSample = 0;
    _lastCharSample = 0;
    std::fill(_scan.begin(), _scan.end(), 0.0f);
}

std::string RttyDecoder::TakeText() {
    std::string out;
    out.swap(_text);
    return out;
}

void RttyDecoder::Process(const float* samples, size_t count) {
    const double minEnergy = std::pow(0.002 * _window, 2.0); // below this a tone is not a signal at all
    const long long scanLen = static_cast<long long>(_scan.size());
    for (size_t n = 0; n < count; ++n) {
        const float x = samples[n];
        _scan[static_cast<size_t>(_sampleIndex % scanLen)] = x;

        const std::complex<float> m(static_cast<float>(x * _markPhase.real()), static_cast<float>(x * _markPhase.imag()));
        const std::complex<float> s(static_cast<float>(x * _spacePhase.real()), static_cast<float>(x * _spacePhase.imag()));
        _markPhase *= _markStep;
        _spacePhase *= _spaceStep;
        if ((_sampleIndex & 0xFFF) == 0) {
            _markPhase /= std::abs(_markPhase);
            _spacePhase /= std::abs(_spacePhase);
        }
        _markSum += std::complex<double>(m) - std::complex<double>(_markRing[_ringPos]);
        _spaceSum += std::complex<double>(s) - std::complex<double>(_spaceRing[_ringPos]);
        _markRing[_ringPos] = m;
        _spaceRing[_ringPos] = s;
        if (++_ringPos >= static_cast<size_t>(_window)) _ringPos = 0;
        ++_sampleIndex;

        const double em = std::norm(_markSum), es = std::norm(_spaceSum);
        const double strong = std::max(em, es), weak = std::min(em, es);
        if (weak < _floor) _floor = weak;
        else _floor += 0.0003 * (weak - _floor);
        // A tone pair is there when the stronger tone stays well above the weaker one's noise floor on average (not just in a lucky
        // noise moment: that would keep auto-tune from ever noticing there is nothing on the pair it was given).
        _ratio += 0.002 * (std::min(strong / (_floor + 1e-30), 1000.0) - _ratio);
        _present = strong > minEnergy && _ratio > 6.0;
        if (_present) {
            _lastSignalSample = _sampleIndex;
            _snrDb = 0.99 * _snrDb + 0.01 * 10.0 * std::log10(strong / std::max(_floor, 1e-30));
        }

        // Auto-tune: with no character decoded for a few seconds the tone pair may simply be the wrong one, so look for it again.
        if (_autoTune && _sampleIndex - _lastCharSample > static_cast<long long>(3.0 * _fs) &&
            _sampleIndex - _lastScanSample > static_cast<long long>(3.0 * _fs) && _sampleIndex >= scanLen) {
            _lastScanSample = _sampleIndex;
            FindTones();
            continue;
        }
        if (!_present) {
            _inChar = false;
            _armed = false;
            continue;
        }

        const double dn = (em - es) / (em + es + 1e-30);
        if (dn > kHysteresis) {
            _lineMark = true;
            // A start bit follows a stop bit (1.5 bit times or more of mark). Requiring about that much mark before arming keeps the
            // decoder from taking a falling edge inside a character's data bits for a start bit when it joins a stream part way through.
            if (!_inChar && ++_markRun >= static_cast<long long>(kMinMarkBits * _window)) _armed = true;
        } else if (dn < -kHysteresis) {
            _markRun = 0;
            if (_lineMark && _armed && !_inChar) { // the line fell from mark to space: a start bit
                _inChar = true;
                _edgeSample = _sampleIndex;
                _bitsRead = 0;
                _code = 0;
            }
            _lineMark = false;
        }

        if (_inChar) {
            const long long due = _edgeSample + static_cast<long long>(std::llround((static_cast<double>(_bitsRead) + kSampleAt) * _window));
            if (_sampleIndex >= due) {
                const bool mark = em > es;
                if (_bitsRead == 0) {
                    if (mark) _inChar = false; // not a start bit after all: a glitch
                } else if (_bitsRead <= 5) {
                    if (mark) _code |= 1 << (_bitsRead - 1);
                } else { // the stop bit
                    _inChar = false;
                    if (mark) {
                        _lastCharSample = _sampleIndex;
                        if (_code == 31) _figures = false;
                        else if (_code == 27) _figures = true;
                        else if (const char c = Baudot(_code, _figures)) {
                            if (c != '\r') _text.push_back(c);
                        }
                    } else {
                        _armed = false; // a framing error: wait for the line to be mark again before looking for a start
                    }
                }
                ++_bitsRead;
            }
        }
    }
}

void RttyDecoder::FindTones() {
    // A Goertzel bank over the last second at 5 Hz steps; the pair `shift` apart with the most energy in both tones.
    const int length = static_cast<int>(_scan.size());
    const double lowHz = 300.0, highHz = 3000.0, stepHz = 5.0;
    const int bins = static_cast<int>((highHz - lowHz) / stepHz) + 1;
    std::vector<double> power(static_cast<size_t>(bins), 0.0);
    // The ring is in time order starting at _sampleIndex % length; for a power estimate the order does not matter.
    for (int b = 0; b < bins; ++b) {
        const double coeff = 2.0 * std::cos(2.0 * std::numbers::pi * (lowHz + b * stepHz) / _fs);
        double s1 = 0.0, s2 = 0.0;
        for (int i = 0; i < length; ++i) {
            const double s0 = _scan[static_cast<size_t>(i)] + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        power[static_cast<size_t>(b)] = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    }
    std::vector<double> sorted = power;
    std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
    const double median = std::max(sorted[sorted.size() / 2], 1e-12);
    const int shiftBins = static_cast<int>(std::lround(_shiftHz / stepHz));
    double bestScore = 0.0;
    int best = -1;
    for (int b = 0; b + shiftBins < bins; ++b) {
        // Each tone's energy is spread over neighbouring bins; take the local peak so a few Hz off still counts.
        auto peak = [&](int centre) {
            double v = 0.0;
            for (int d = -2; d <= 2; ++d) {
                const int k = centre + d;
                if (k >= 0 && k < bins) v = std::max(v, power[static_cast<size_t>(k)]);
            }
            return v;
        };
        const double score = std::sqrt(peak(b) * peak(b + shiftBins));
        if (score > bestScore && power[static_cast<size_t>(b)] >= peak(b) && power[static_cast<size_t>(b + shiftBins)] >= peak(b + shiftBins)) {
            bestScore = score;
            best = b;
        }
    }
    if (best < 0 || bestScore < 30.0 * median) return;
    // Keyed tones are smeared over about +-45 Hz, so the strongest bin is not their centre: take the power-weighted centre of each tone
    // (within +-35 Hz) and average the two, with the shift removed from the upper one.
    auto centroid = [&](int centre) {
        double sumP = 0.0, sumFP = 0.0;
        for (int d = -7; d <= 7; ++d) {
            const int k = centre + d;
            if (k < 0 || k >= bins) continue;
            const double p = power[static_cast<size_t>(k)];
            sumP += p;
            sumFP += p * (lowHz + k * stepHz);
        }
        return sumP > 0.0 ? sumFP / sumP : lowHz + centre * stepHz;
    };
    const double lowTone = 0.5 * (centroid(best) + centroid(best + shiftBins) - _shiftHz);
    const double markHz = _reverse ? lowTone + _shiftHz : lowTone;
    if (std::abs(markHz - _markHz) < 10.0) return; // already there: do not disturb a character in progress
    Configure(markHz, _shiftHz, _baud, _reverse);
}

} // namespace hl2::textmodes
