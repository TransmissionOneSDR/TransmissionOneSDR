#include "hl2/textmodes/psk31_decoder.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace hl2::textmodes {

namespace {

// The standard PSK31 varicode, indexed by ASCII code (0..127).
constexpr const char* kVaricode[128] = {
    "1010101011", "1011011011", "1011101101", "1101110111", "1011101011", "1101011111", "1011101111", "1011111101",
    "1011111111", "11101111",   "11101",      "1101101111", "1011011101", "11111",      "1101110101", "1110101011",
    "1011110111", "1011110101", "1110101101", "1110101111", "1101011011", "1101101011", "1101101101", "1101010111",
    "1101111011", "1101111101", "1110110111", "1101010101", "1101011101", "1110111011", "1011111011", "1101111111",
    "1",          "111111111",  "101011111",  "111110101",  "111011011",  "1011010101", "1010111011", "101111111",
    "11111011",   "11110111",   "101101111",  "111011111",  "1110101",    "110101",     "1010111",    "110101111",
    "10110111",   "10111101",   "11101101",   "11111111",   "101110111",  "101011011",  "101101011",  "110101101",
    "110101011",  "110110111",  "11110101",   "110111101",  "111101101",  "1010101",    "111010111",  "1010101111",
    "1010111101", "1111101",    "11101011",   "10101101",   "10110101",   "1110111",    "11011011",   "11111101",
    "101010101",  "1111111",    "111111101",  "101111101",  "11010111",   "10111011",   "11011101",   "10101011",
    "11010101",   "111011101",  "10101111",   "1101111",    "1101101",    "101010111",  "110110101",  "101011101",
    "101110101",  "101111011",  "1010101101", "111110111",  "111101111",  "111111011",  "1010111111", "101101101",
    "1011011111", "1011",       "1011111",    "101111",     "101101",     "11",         "111101",     "1011011",
    "101011",     "1101",       "111101011",  "10111111",   "11011",      "111011",     "1111",       "111",
    "111111",     "110111111",  "10101",      "10111",      "101",        "110111",     "1111011",    "1101011",
    "11011111",   "1011101",    "111010101",  "1010110111", "110111011",  "1010110101", "1011010111", "1110110101",
};

const std::map<std::string, char>& Reverse() {
    static const std::map<std::string, char> table = [] {
        std::map<std::string, char> t;
        for (int c = 0; c < 128; ++c) t.emplace(kVaricode[c], static_cast<char>(c));
        return t;
    }();
    return table;
}


} // namespace

std::string Psk31Decoder::VaricodeOf(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    return u < 128 ? std::string(kVaricode[u]) : std::string();
}

char Psk31Decoder::CharOfVaricode(const std::string& code) {
    const auto it = Reverse().find(code);
    return it == Reverse().end() ? '\0' : it->second;
}

Psk31Decoder::Psk31Decoder(double sampleRate) : _fs(sampleRate) {
    _fold.assign(kSymbolSamples, 0.0);
    _ring.assign(kSymbolSamples, {0.0f, 0.0f});
    _scan.assign(static_cast<size_t>(sampleRate), 0.0f);
    SetStep();
}

void Psk31Decoder::SetBaud(double baud) {
    if (!(baud >= 10.0 && baud <= 2000.0)) baud = 31.25;   // a zero, negative or NaN baud would divide by zero below
    _decimation = std::max(1, static_cast<int>(std::lround(_fs / (kSymbolSamples * baud))));
    _symbolSeconds = 1.0 / baud;
    _wide = baud > 70.0;
    _accum = {0.0, 0.0};
    _accumCount = 0;
    SetCarrierHz(_carrierHz);
}

void Psk31Decoder::SetQpsk(bool on) {
    _qpsk = on;
    // QPSK has only a quarter of its phase changes at 180 degrees, so the amplitude dips at the symbol boundaries are shallower.
    _dipLimit = on ? 0.8 : 0.45;
    _unlockContrast = on ? 0.97 : 0.8;
    _vit.Reset();
    SetCarrierHz(_carrierHz);
}

namespace {
int Parity5(int v) {
    v ^= v >> 4;
    v ^= v >> 2;
    v ^= v >> 1;
    return v & 1;
}
// The coded pair for a 5 bit register: poly 0x17 gives the high bit, 0x19 the low bit (as in fldigi's encoder).
int CodedPair(int reg) { return (Parity5(reg & 0x17) << 1) | Parity5(reg & 0x19); }
} // namespace

void Psk31Decoder::Viterbi::Reset() {
    for (int& m : metric) m = 0;
    t = 0;
}

int Psk31Decoder::Viterbi::Step(int rxSymbol) {
    int next[16];
    const int col = static_cast<int>(t % (kDepth + 1));
    for (int& n : next) n = 1 << 28;
    for (int s = 0; s < 16; ++s) {
        for (int b = 0; b < 2; ++b) {
            const int reg = ((s << 1) | b) & 0x1F;
            const int ns = reg & 0xF;
            const int diff = CodedPair(reg) ^ rxSymbol;
            const int cost = metric[s] + (diff & 1) + ((diff >> 1) & 1);
            if (cost < next[ns]) {
                next[ns] = cost;
                prev[col][ns] = static_cast<std::uint8_t>(s);
                inbit[col][ns] = static_cast<std::uint8_t>(b);
            }
        }
    }
    int best = 0;
    for (int s = 1; s < 16; ++s)
        if (next[s] < next[best]) best = s;
    const int floorMetric = next[best];
    for (int s = 0; s < 16; ++s) metric[s] = next[s] - floorMetric;
    ++t;
    if (t < kDepth) return -1;
    int s = best;
    for (int j = 0; j < kDepth - 1; ++j) s = prev[static_cast<int>((t - 1 - j) % (kDepth + 1))][s];
    return inbit[static_cast<int>((t - 1 - (kDepth - 1)) % (kDepth + 1))][s];
}

void Psk31Decoder::SetStep() { _step = std::polar(1.0, -2.0 * std::numbers::pi * _carrierHz / _fs); }

void Psk31Decoder::SetCarrierHz(double hz) {
    _carrierHz = hz;
    SetStep();
    _haveNull = false;
    _nextEnd = -1;
    _havePrevious = false;
    _locked = false;
    _bits.clear();
    _vit.Reset();
    std::fill(_fold.begin(), _fold.end(), 0.0);
    _symbolCount = 0;
    _decIndex = 0;
    _coherence = 0.0;
}

void Psk31Decoder::Reset() {
    SetCarrierHz(_carrierHz);
    _text.clear();
    _sampleIndex = 0;
    _decIndex = 0;
    _accum = {0.0, 0.0};
    _accumCount = 0;
    _sum = {0.0, 0.0};
    _energy = 0.0;
    _coherence = 0.0;
    std::fill(_ring.begin(), _ring.end(), std::complex<float>{0.0f, 0.0f});
    _re2 = _im2 = 0.0;
    _snrDb = 0.0;
    _lastLockSample = 0;
    _lastScanSample = 0;
    std::fill(_scan.begin(), _scan.end(), 0.0f);
}

std::string Psk31Decoder::TakeText() {
    std::string out;
    out.swap(_text);
    return out;
}

void Psk31Decoder::Process(const float* samples, size_t count) {
    const long long scanLen = static_cast<long long>(_scan.size());
    for (size_t n = 0; n < count; ++n) {
        const float x = samples[n];
        _scan[static_cast<size_t>(_sampleIndex % scanLen)] = x;
        _accum += static_cast<double>(x) * _phase;
        _phase *= _step;
        if ((_sampleIndex & 0xFFF) == 0) _phase /= std::abs(_phase);
        ++_sampleIndex;
        if (++_accumCount == _decimation) {
            OnDecimated(std::complex<float>(static_cast<float>(_accum.real() / _decimation), static_cast<float>(_accum.imag() / _decimation)));
            _accum = {0.0, 0.0};
            _accumCount = 0;
        }
        if (_autoCarrier && !_wide && !_locked && _sampleIndex >= scanLen && _sampleIndex - _lastLockSample > static_cast<long long>(3.0 * _fs) &&
            _sampleIndex - _lastScanSample > static_cast<long long>(3.0 * _fs)) {
            _lastScanSample = _sampleIndex;
            FindCarrier();
        }
    }
}

void Psk31Decoder::OnDecimated(std::complex<float> z) {
    const size_t phase = static_cast<size_t>(_decIndex % kSymbolSamples);
    const double power = std::norm(z);
    // The first readings are a plain average (so the folded power is not biased by its start value); later ones a slow running average.
    const double foldRate = std::max(0.01, 1.0 / (static_cast<double>(_decIndex / kSymbolSamples) + 2.0));
    _fold[phase] += foldRate * (power - _fold[phase]);
    _sum += std::complex<double>(z) - std::complex<double>(_ring[phase]);
    _energy += power - std::norm(_ring[phase]);
    _ring[phase] = z;
    ++_decIndex;

    // Where the amplitude dips: the circular centre of the folded power's deficit below its mean.
    if ((_decIndex % kSymbolSamples) == 0) {
        double mean = 0.0, lowest = _fold[0];
        for (double v : _fold) {
            mean += v;
            lowest = std::min(lowest, v);
        }
        mean /= kSymbolSamples;
        const double contrast = mean > 0.0 ? lowest / mean : 1.0;
        if (mean > 1e-12 && contrast < _dipLimit) {
            std::complex<double> centre{0.0, 0.0};
            for (int i = 0; i < kSymbolSamples; ++i) {
                const double deficit = std::max(0.0, 0.7 * mean - _fold[static_cast<size_t>(i)]);
                centre += deficit * std::polar(1.0, 2.0 * std::numbers::pi * i / kSymbolSamples);
            }
            if (std::abs(centre) > 0.0) {
                double angle = std::arg(centre);
                if (angle < 0.0) angle += 2.0 * std::numbers::pi;
                const double measured = angle / (2.0 * std::numbers::pi) * kSymbolSamples;
                if (!_haveNull) {
                    _nullPhase = measured;
                } else {
                    // Follow slowly: data with long runs of ones has few dips, and one poor reading must not move the symbol timing.
                    double delta = measured - _nullPhase;
                    if (delta > kSymbolSamples / 2.0) delta -= kSymbolSamples;
                    if (delta < -kSymbolSamples / 2.0) delta += kSymbolSamples;
                    _nullPhase += 0.1 * delta;
                    if (_nullPhase < 0.0) _nullPhase += kSymbolSamples;
                    if (_nullPhase >= kSymbolSamples) _nullPhase -= kSymbolSamples;
                }
                _haveNull = true;
            }
            // Locked once the timing has settled and the energy really sits at the carrier (a keyed signal off to one side, or noise
            // with a chance dip, is not coherent after the symbol sum).
            if (_symbolCount > 40 && _coherence > 0.25) _locked = true;
            else if (_locked && _coherence < 0.12) _locked = false;
        } else if (_locked && (contrast > _unlockContrast || _coherence < 0.12)) {
            _locked = false;
            _havePrevious = false;
            _bits.clear();
            _vit.Reset();
        }
    }

    if (!_haveNull) return;
    // The symbol that just ended began at the dip: the window of 96 samples ending one sample before the dip's phase comes round again.
    // The end of each symbol is scheduled one symbol after the last, nudged by at most one sample a symbol towards the measured dip, so a
    // timing estimate hovering at a rounding boundary can never fire two symbol ends a sample apart.
    const long long current = _decIndex - 1;
    const int endPhase = (static_cast<int>(std::lround(_nullPhase)) + kSymbolSamples - 1) % kSymbolSamples;
    if (_nextEnd < 0) {
        const int ahead = (endPhase - static_cast<int>(current % kSymbolSamples) + kSymbolSamples) % kSymbolSamples;
        _nextEnd = current + ahead;
    }
    if (current == _nextEnd) {
        int error = endPhase - static_cast<int>(_nextEnd % kSymbolSamples); // how far the measured dip says the end should move
        if (error > kSymbolSamples / 2) error -= kSymbolSamples;
        if (error < -kSymbolSamples / 2) error += kSymbolSamples;
        _nextEnd += kSymbolSamples + (error > 0) - (error < 0);
        ++_symbolCount;
        // How much of the energy in this symbol is at the carrier: |sum|^2 against the number of samples times their energy. About 1 for
        // a steady carrier, 0.5 to 0.8 for BPSK, about 1/96 for noise or a signal that is not at the carrier.
        if (_energy > 1e-20) _coherence += 0.1 * (std::norm(_sum) / (kSymbolSamples * _energy) - _coherence);
        OnSymbol(_sum);
    }
}

void Psk31Decoder::OnSymbol(std::complex<double> sum) {
    if (_havePrevious && std::abs(_previous) > 0.0 && std::abs(sum) > 0.0) {
        const std::complex<double> d = sum * std::conj(_previous);
        if (_locked) {
            _lastLockSample = _sampleIndex;
            if (_qpsk) {
                // Which of the four phase shifts, then the coded pair it stands for (0 -> 180, 1 -> 90, 2 -> 0, 3 -> 270 degrees).
                const int quarter = static_cast<int>(std::lround(std::arg(d) / (std::numbers::pi / 2.0))) & 3;
                static const int kPairOfQuarter[4] = {2, 1, 0, 3};
                const std::complex<double> d4 = (d * d) * (d * d);
                const double err = std::arg(d4) / 4.0;
                _re2 += 0.05 * (std::cos(err) * std::cos(err) - _re2);
                _im2 += 0.05 * (std::sin(err) * std::sin(err) - _im2);
                _snrDb = std::clamp(10.0 * std::log10(std::max(_re2, 1e-30) / (2.0 * std::max(_im2, 1e-30))), -10.0, 40.0);
                _carrierHz += 0.05 * err / (2.0 * std::numbers::pi * _symbolSeconds);
                SetStep();
                const int decided = _vit.Step(kPairOfQuarter[quarter]);
                _previous = sum;
                if (decided >= 0) HandleBit(decided == 1);
                return;
            }
            const bool bit = d.real() > 0.0;
            _re2 += 0.05 * (d.real() * d.real() - _re2);
            _im2 += 0.05 * (d.imag() * d.imag() - _im2);
            _snrDb = std::clamp(10.0 * std::log10(std::max(_re2, 1e-30) / (2.0 * std::max(_im2, 1e-30))), -10.0, 40.0);

            // Carrier following: the phase drift per symbol (after taking the +-1 of the data out by squaring) is the frequency error.
            const double theta = 0.5 * std::arg(d * d);
            const double errorHz = theta / (2.0 * std::numbers::pi * _symbolSeconds);
            _carrierHz += 0.05 * errorHz;
            SetStep();

            _previous = sum;
            HandleBit(bit);
            return;
        }
    }
    _previous = sum;
    _havePrevious = true;
}

// One decoded bit: idle reversals between characters carry no data; a character is its varicode followed by "00".
void Psk31Decoder::HandleBit(bool bit) {
    if (_bits.empty() && !bit) return;
    _bits.push_back(bit ? '1' : '0');
    const size_t n = _bits.size();
    if (n >= 2 && _bits[n - 1] == '0' && _bits[n - 2] == '0') {
        const std::string code = _bits.substr(0, n - 2);
        _bits.clear();
        if (!code.empty()) {
            const char c = CharOfVaricode(code);
            if (c == '\r') _text.push_back('\n');
            else if (c >= 32 && c < 127) _text.push_back(c);
        }
    } else if (n > 12) {
        _bits.clear(); // no varicode is this long: noise
    }
}

void Psk31Decoder::FindCarrier() {
    // A Goertzel bank over the last second at 2 Hz steps; the strongest narrow peak well above the typical level.
    const int length = static_cast<int>(_scan.size());
    const double lowHz = 300.0, highHz = 3000.0, stepHz = 2.0;
    const int bins = static_cast<int>((highHz - lowHz) / stepHz) + 1;
    std::vector<double> power(static_cast<size_t>(bins), 0.0);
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
    int best = 0;
    for (int b = 1; b < bins; ++b)
        if (power[static_cast<size_t>(b)] > power[static_cast<size_t>(best)]) best = b;
    if (power[static_cast<size_t>(best)] < 50.0 * median) return;
    // The centre of the signal's power. An idle signal (nothing but reversals) has no carrier line, only two lines 15.6 Hz either side of
    // its centre, so the strongest bin is not the centre: take the power-weighted centre within +-45 Hz, twice, the second time around
    // the first answer.
    double centre = lowHz + best * stepHz;
    for (int pass = 0; pass < 2; ++pass) {
        double sumP = 0.0, sumFP = 0.0;
        for (int k = 0; k < bins; ++k) {
            const double f = lowHz + k * stepHz;
            if (std::abs(f - centre) > 45.0) continue;
            const double p = power[static_cast<size_t>(k)];
            sumP += p;
            sumFP += p * f;
        }
        if (sumP > 0.0) centre = sumFP / sumP;
    }
    if (std::abs(centre - _carrierHz) < 3.0) return;
    SetCarrierHz(centre);
}

} // namespace hl2::textmodes
