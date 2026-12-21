#include "hl2/textmodes/sstv_decoder.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::textmodes {

namespace {

constexpr double kBlackHz = 1500.0;
constexpr double kWhiteHz = 2300.0;
constexpr double kSyncHz = 1200.0;
constexpr int kMixHz = 1900;
constexpr int kFirLength = 63;
constexpr double kFirCutoffHz = 1900.0;
constexpr int kLostSyncLimit = 25;       // lines in a row without a sync pulse before the picture is given up

// Where things are in a line, in seconds from the start of the sync pulse used to follow the timing. Negative: before it (Scottie
// sends blue and green ahead of its sync).
struct Timing {
    double sync;
    double period;
    double firstSyncOffset;   // from the end of the VIS stop bit to the start of the first sync pulse
    double green, blue, red;  // scan starts (colour sequential modes)
    double scan;              // length of one colour scan (Martin, Scottie) or component scan (PD)
    SstvKind kind;
};

Timing TimingOf(SstvMode mode) {
    const SstvSpec& spec = SstvSpecOf(mode);
    switch (spec.kind) {
    case SstvKind::Martin: {
        const double scan = spec.scanSeconds;
        const double sync = 0.004862, porch = 0.000572;
        const double g = sync + porch;
        const double b = g + scan + porch;
        const double r = b + scan + porch;
        return {sync, sync + 4 * porch + 3 * scan, 0.0, g, b, r, scan, SstvKind::Martin};
    }
    case SstvKind::Scottie: {
        const double scan = spec.scanSeconds;
        const double sync = 0.009, porch = 0.0015;
        const double g = -(2 * scan + porch);
        const double b = -scan;
        const double r = sync + porch;
        return {sync, sync + 3 * porch + 3 * scan, sync + porch - g, g, b, r, scan, SstvKind::Scottie};
    }
    case SstvKind::Robot36: return {0.009, 0.150, 0.0, 0.0, 0.0, 0.0, 0.088, SstvKind::Robot36};
    case SstvKind::Robot72: return {0.009, 0.300, 0.0, 0.0, 0.0, 0.0, 0.138, SstvKind::Robot72};
    case SstvKind::Pd: return {0.020, 0.02208 + 4 * spec.scanSeconds, 0.0, 0.0, 0.0, 0.0, spec.scanSeconds, SstvKind::Pd};
    }
    return {};
}

bool Near(float f, double centre, double tolerance) { return std::fabs(static_cast<double>(f) - centre) < tolerance; }

} // namespace

SstvDecoder::SstvDecoder(double sampleRate) : _fs(sampleRate), _block(std::max(1, static_cast<int>(std::lround(sampleRate / 1000.0)))) {
    _nextBlockEnd = _block;
    // Hamming windowed sinc low-pass: flat across the mixed-down band (-800 .. +400 Hz), well down by 3 kHz where the image of the
    // negative-frequency half of the signal lands.
    _oscStep = std::polar(1.0, -2.0 * std::numbers::pi * kMixHz / _fs);
    _taps.assign(kFirLength, 0.0f);
    const int half = kFirLength / 2;
    double total = 0.0;
    for (int i = 0; i < kFirLength; ++i) {
        const double m = i - half;
        const double wc = 2.0 * std::numbers::pi * kFirCutoffHz / _fs;
        const double sinc = m == 0.0 ? wc / std::numbers::pi : std::sin(wc * m) / (std::numbers::pi * m);
        const double w = 0.54 - 0.46 * std::cos(2.0 * std::numbers::pi * i / (kFirLength - 1));
        _taps[static_cast<size_t>(i)] = static_cast<float>(sinc * w);
        total += sinc * w;
    }
    for (float& t : _taps) t = static_cast<float>(t / total);
    _hist.assign(kFirLength, {0.0f, 0.0f});
}

void SstvDecoder::Reset() {
    _osc = {1.0, 0.0};
    std::fill(_hist.begin(), _hist.end(), std::complex<float>{0.0f, 0.0f});
    _previous = {0.0f, 0.0f};
    _f.clear();
    _g.clear();
    _fBase = _samples;
    _gBase = _samples / _block;
    _nextBlockEnd = (_samples / _block + 1) * _block;
    _receiving = false;
    _finished = false;
    _image.clear();
    _linesDone = 0;
    _rejectedHeaders = 0;
    _lastRejectedCode = -1;
}

void SstvDecoder::Process(const float* samples, size_t count) {
    for (size_t i = 0; i < count; ++i) FeedSample(samples[i]);
}

void SstvDecoder::FeedSample(float x) {
    // Mix down, then low-pass.
    _hist[_histPos] = std::complex<float>(static_cast<float>(x * _osc.real()), static_cast<float>(x * _osc.imag()));
    _osc *= _oscStep;
    if ((_samples & 0xFFF) == 0) _osc /= std::abs(_osc);
    _histPos = (_histPos + 1) % kFirLength;
    std::complex<float> z{0.0f, 0.0f};
    for (int i = 0; i < kFirLength; ++i) z += _taps[static_cast<size_t>(i)] * _hist[(_histPos + kFirLength - 1 - static_cast<size_t>(i)) % kFirLength];
    const std::complex<float> d = z * std::conj(_previous);
    _previous = z;
    const float freq = static_cast<float>(kMixHz + std::atan2(d.imag(), d.real()) * _fs / (2.0 * std::numbers::pi));
    if (_f.empty()) _fBase = _samples;
    _f.push_back(freq);
    ++_samples;

    if (_samples >= _nextBlockEnd) {
        AppendBlock();
        if (_receiving) DecodeLines();
        else TryVis();
        Trim();
    }
}

float SstvDecoder::FreqAt(long long index) const {
    const long long i = index - _fBase;
    if (i < 0 || i >= static_cast<long long>(_f.size())) return 0.0f;
    return _f[static_cast<size_t>(i)];
}

void SstvDecoder::AppendBlock() {
    const long long first = _nextBlockEnd - _block;
    std::vector<float> w(static_cast<size_t>(_block));
    for (int i = 0; i < _block; ++i) w[static_cast<size_t>(i)] = FreqAt(first + i);
    std::nth_element(w.begin(), w.begin() + w.size() / 2, w.end());
    if (_g.empty()) _gBase = first / _block;
    _g.push_back(w[w.size() / 2]);
    _nextBlockEnd += _block;
}

void SstvDecoder::TryVis() {
    const long long end = _gBase + static_cast<long long>(_g.size()) - 1; // newest millisecond block
    const long long p = end - 301;                                       // where a start bit would begin if the whole header just ended
    if (p - 570 < _gBase) return;
    const auto G = [&](long long j) { return _g[static_cast<size_t>(j - _gBase)]; };

    if (!(Near(G(p), kSyncHz, 70) && Near(G(p + 1), kSyncHz, 70) && Near(G(p - 2), 1900.0, 120))) return;
    int startBit = 0;
    for (long long j = p + 1; j <= p + 28; ++j) startBit += Near(G(j), kSyncHz, 70);
    if (startBit < 25) return;
    int leader2 = 0;
    for (long long j = p - 295; j <= p - 6; ++j) leader2 += Near(G(j), 1900.0, 120);
    if (leader2 < 255) return;
    int pause = 0;
    for (long long j = p - 311; j <= p - 300; ++j) pause += Near(G(j), kSyncHz, 70);
    if (pause < 5) return;
    int leader1 = 0;
    for (long long j = p - 570; j <= p - 330; ++j) leader1 += Near(G(j), 1900.0, 120);
    if (leader1 < 205) return;

    int code = 0, ones = 0;
    for (int k = 0; k < 8; ++k) {
        std::vector<float> w;
        for (long long j = p + 30 + 30 * k + 8; j < p + 30 + 30 * k + 22; ++j) w.push_back(G(j));
        std::sort(w.begin(), w.end());
        const bool bit = w[w.size() / 2] < kSyncHz;
        ones += bit;
        if (k < 7 && bit) code |= 1 << k;
    }
    // The same header matches over a few milliseconds in a row: count it once.
    const auto refuse = [&](int why) {
        if (end - _lastRejectedBlock > 1000) ++_rejectedHeaders;
        _lastRejectedBlock = end;
        _lastRejectedCode = why;
    };
    if (ones & 1) {   // parity
        refuse(-2);
        return;
    }
    int found = -1;
    for (int m = 0; m < kSstvModeCount; ++m)
        if (SstvVisCode(static_cast<SstvMode>(m)) == code) found = m;
    if (found < 0) {
        refuse(code);
        return;
    }

    _mode = static_cast<SstvMode>(found);
    const Timing t = TimingOf(_mode);
    const auto width = static_cast<size_t>(SstvWidth(_mode));
    _image.assign(width * static_cast<size_t>(SstvHeight(_mode)) * 3, 0);
    _linesDone = 0;
    _lostSyncs = 0;
    _lastSync = -1.0;
    _period = t.period * _fs;
    _syncPredicted = static_cast<double>(p + 300) * _block + t.firstSyncOffset * _fs;
    for (auto& v : _luma) v.assign(width, 0.0);
    _ry.assign(width, 128.0);
    _by.assign(width, 128.0);
    _receiving = true;
    ++_started;
}

int SstvDecoder::LeaderMilliseconds() const {
    int n = 0;
    const size_t from = _g.size() > 300 ? _g.size() - 300 : 0;
    for (size_t i = from; i < _g.size(); ++i) n += Near(_g[i], 1900.0, 120);
    return n;
}

bool SstvDecoder::FindSync(double predicted, double syncSamples, bool useEnd, double& startOut) const {
    const long long lo = static_cast<long long>(predicted - 0.012 * _fs);
    const long long hi = static_cast<long long>(predicted + 0.012 * _fs + syncSamples);
    const double aim = predicted + syncSamples / 2.0;
    bool have = false;
    double bestDistance = 1e18;
    long long runStart = -1;
    for (long long i = lo; i <= hi + 1; ++i) {
        const bool in = i <= hi && Near(FreqAt(i), kSyncHz, 110);
        if (in && runStart < 0) runStart = i;
        if (!in && runStart >= 0) {
            const double len = static_cast<double>(i - runStart);
            const double centre = static_cast<double>(runStart) + len / 2.0;
            if (len >= 0.5 * syncSamples && std::fabs(centre - aim) < bestDistance) {
                bestDistance = std::fabs(centre - aim);
                startOut = useEnd ? static_cast<double>(i) - syncSamples : centre - syncSamples / 2.0;
                have = true;
            }
            runStart = -1;
        }
    }
    return have;
}

void SstvDecoder::ReadScan(double start, double duration, int pixels, std::vector<double>& out) const {
    out.assign(static_cast<size_t>(pixels), 0.0);
    const double per = duration * _fs / pixels;
    for (int p = 0; p < pixels; ++p) {
        const double a = start * _fs + p * per;
        // The middle of the pixel's time: its edges are where the tone is changing.
        long long i0 = static_cast<long long>(std::ceil(a + 0.25 * per));
        long long i1 = static_cast<long long>(std::floor(a + 0.75 * per));
        if (i1 < i0) i1 = i0;
        double sum = 0.0;
        for (long long i = i0; i <= i1; ++i) sum += FreqAt(i);
        const double mean = sum / static_cast<double>(i1 - i0 + 1);
        out[static_cast<size_t>(p)] = std::clamp((mean - kBlackHz) / (kWhiteHz - kBlackHz) * 255.0, 0.0, 255.0);
    }
}

void SstvDecoder::DecodeLines() {
    while (_receiving && DecodeLine()) {
    }
}

bool SstvDecoder::DecodeLine() {
    const Timing t = TimingOf(_mode);
    const int height = SstvHeight(_mode);
    const int width = SstvWidth(_mode);
    const double syncSamples = t.sync * _fs;
    double lastOffset = 0.0;
    switch (t.kind) {
    case SstvKind::Martin:
    case SstvKind::Scottie: lastOffset = t.red + t.scan; break;
    case SstvKind::Robot36: lastOffset = 0.150; break;
    case SstvKind::Robot72: lastOffset = 0.300; break;
    case SstvKind::Pd: lastOffset = t.period; break;
    }
    const long long needed = static_cast<long long>(_syncPredicted + (lastOffset + 0.03) * _fs + syncSamples);
    if (_fBase + static_cast<long long>(_f.size()) <= needed) return false; // the line has not all arrived yet

    const bool scottie = t.kind == SstvKind::Scottie;
    double start = 0.0;
    const bool found = FindSync(_syncPredicted, syncSamples, _linesDone == 0 && !scottie, start);
    if (!found) {
        start = _syncPredicted;
        ++_lostSyncs;
    } else {
        _lostSyncs = 0;
        if (_lastSync >= 0.0) {
            const double measured = start - _lastSync;
            if (std::fabs(measured - _period) < 0.01 * _period) _period += 0.2 * (measured - _period);
        }
    }
    _lastSync = start;
    const double s = start / _fs; // seconds on the absolute sample clock

    const int row = _linesDone;
    int rowsDone = 1;
    // Reads a half-width colour scan and spreads it over the full width.
    const auto readHalf = [&](double at, double seconds, std::vector<double>& out) {
        std::vector<double> half;
        ReadScan(at, seconds, width / 2, half);
        out.resize(static_cast<size_t>(width));
        for (int x = 0; x < width; ++x) out[static_cast<size_t>(x)] = half[static_cast<size_t>(x / 2)];
    };
    switch (t.kind) {
    case SstvKind::Martin:
    case SstvKind::Scottie: {
        std::vector<double> g, b, r;
        ReadScan(s + t.green, t.scan, width, g);
        ReadScan(s + t.blue, t.scan, width, b);
        ReadScan(s + t.red, t.scan, width, r);
        for (int x = 0; x < width; ++x) {
            std::uint8_t* px = &_image[(static_cast<size_t>(row) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 3];
            px[0] = static_cast<std::uint8_t>(r[static_cast<size_t>(x)]);
            px[1] = static_cast<std::uint8_t>(g[static_cast<size_t>(x)]);
            px[2] = static_cast<std::uint8_t>(b[static_cast<size_t>(x)]);
        }
        break;
    }
    case SstvKind::Robot36: {
        std::swap(_luma[0], _luma[1]);
        ReadScan(s + 0.012, 0.088, width, _luma[1]);
        // The separator before the colour tells which difference follows: 1500 Hz for R-Y, 2300 Hz for B-Y.
        double sep = 0.0;
        int n = 0;
        for (long long i = static_cast<long long>((s + 0.1015) * _fs); i <= static_cast<long long>((s + 0.1035) * _fs); ++i, ++n) sep += FreqAt(i);
        sep /= std::max(1, n);
        if (sep < 1900.0) {
            readHalf(s + 0.106, 0.044, _ry);
            std::fill(_by.begin(), _by.end(), 128.0); // until the B-Y line of the pair arrives
            RenderYuvRow(row, _luma[1]);
        } else {
            readHalf(s + 0.106, 0.044, _by);
            RenderYuvRow(row, _luma[1]);
            if (row > 0) RenderYuvRow(row - 1, _luma[0]); // the row before gets the same colour
        }
        break;
    }
    case SstvKind::Robot72: {
        ReadScan(s + 0.012, 0.138, width, _luma[1]);
        readHalf(s + 0.156, 0.069, _ry);
        readHalf(s + 0.231, 0.069, _by);
        RenderYuvRow(row, _luma[1]);
        break;
    }
    case SstvKind::Pd: {
        const double T = t.scan;
        const double first = 0.02208;
        ReadScan(s + first, T, width, _luma[0]);
        ReadScan(s + first + T, T, width, _ry);
        ReadScan(s + first + 2 * T, T, width, _by);
        ReadScan(s + first + 3 * T, T, width, _luma[1]);
        RenderYuvRow(row, _luma[0]);
        if (row + 1 < height) RenderYuvRow(row + 1, _luma[1]);
        rowsDone = 2;
        break;
    }
    }

    _linesDone += rowsDone;
    _syncPredicted = start + _period;
    if (_linesDone >= height || _lostSyncs >= kLostSyncLimit) {
        _receiving = false;
        _finished = true;
    }
    return true;
}

// Writes one row from its luminance and the colour differences held in _ry / _by.
void SstvDecoder::RenderYuvRow(int row, const std::vector<double>& luma) {
    const auto width = static_cast<size_t>(SstvWidth(_mode));
    for (size_t x = 0; x < width; ++x) {
        double r, g, b;
        SstvYuvToRgb(luma[x], _ry[x], _by[x], r, g, b);
        std::uint8_t* px = &_image[(static_cast<size_t>(row) * width + x) * 3];
        px[0] = static_cast<std::uint8_t>(std::clamp(r, 0.0, 255.0));
        px[1] = static_cast<std::uint8_t>(std::clamp(g, 0.0, 255.0));
        px[2] = static_cast<std::uint8_t>(std::clamp(b, 0.0, 255.0));
    }
}

void SstvDecoder::Trim() {
    // Keep what is still needed: while receiving, from just before the next line; while waiting for a header, the last 1.1 s of
    // millisecond blocks (a whole VIS header and the leader before it) and a short stretch of the raw track.
    const long long keepF = _receiving ? static_cast<long long>(_syncPredicted - 0.35 * _fs) : _samples - static_cast<long long>(0.2 * _fs);
    if (keepF > _fBase + static_cast<long long>(_f.size()) / 2 && keepF > _fBase) {
        const auto drop = static_cast<size_t>(std::min<long long>(keepF - _fBase, static_cast<long long>(_f.size())));
        _f.erase(_f.begin(), _f.begin() + static_cast<std::ptrdiff_t>(drop));
        _fBase += static_cast<long long>(drop);
    }
    if (_g.size() > 2200) {
        const size_t drop = _g.size() - 1100;
        _g.erase(_g.begin(), _g.begin() + static_cast<std::ptrdiff_t>(drop));
        _gBase += static_cast<long long>(drop);
    }
}

} // namespace hl2::textmodes
