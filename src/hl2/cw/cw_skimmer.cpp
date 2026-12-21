#include "hl2/cw/cw_skimmer.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::cw {

namespace {

constexpr float kOnRatio = 16.0f;       // key down: 12 dB over the bin's noise
constexpr float kOffRatio = 4.0f;       // key up again: back under 6 dB
constexpr float kSpawnToggles = 4.0f;   // two dots' worth of key changes within a few seconds
constexpr float kToggleDecay = 0.9985f; // about 3.5 s at 187 frames a second
constexpr int kDebounceFrames = 2;
constexpr double kIdleSeconds = 8.0;    // a channel with no key-down this long is closed
constexpr double kLineGapSeconds = 2.5; // a pause this long ends a line
constexpr size_t kMaxLineChars = 80;
constexpr int kSamplesPerFrame = 256;   // pseudo audio at 48 kHz for one 1024-sample frame at 192 kHz
constexpr double kPseudoToneHz = 700.0;
constexpr double kPseudoRate = 48000.0;

bool Plausible(const std::string& text) {
    size_t useful = 0, common = 0;
    for (char c : text) {
        if (c == ' ') continue;
        ++useful;
        if (c == 'E' || c == 'T') ++common;
    }
    return useful >= 3 && common * 10 < useful * 6; // noise decodes as a run of E and T
}

std::string Tidy(const std::string& text) {
    std::string out;
    for (char c : text) {
        if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
        out.push_back(c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

} // namespace

struct CwSkimmer::Channel {
    explicit Channel(int bin) : bin(bin), decoder(kPseudoRate) {}
    int bin;
    CwDecoder decoder;
    float scale = 1e-9f;           // recent strong amplitude, to keep the pseudo tone within +-1
    double phase = 0.0;
    std::string text;
    long long lastTextFrame = 0;
    long long lastOnFrame = 0;
    double weightSum = 0.0, weightedOffset = 0.0; // centroid of the bin power, in bins beside the channel's bin
    float snrDb = 0.0f;
};

CwSkimmer::CwSkimmer(double sampleRateHz, int maxChannels) : _fs(sampleRateHz), _maxChannels(std::max(1, maxChannels)) {
    _binHz = _fs / kFftSize;
    _frameSeconds = kHop / _fs;
    _window.resize(kFftSize);
    for (int n = 0; n < kFftSize; ++n)
        _window[static_cast<size_t>(n)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * n / kFftSize));
    _twiddle.resize(kFftSize / 2);
    for (int k = 0; k < kFftSize / 2; ++k)
        _twiddle[static_cast<size_t>(k)] = std::polar(1.0f, static_cast<float>(-2.0 * std::numbers::pi * k / kFftSize));
    _bitReverse.resize(kFftSize);
    int bits = 0;
    while ((1 << bits) < kFftSize) ++bits;
    for (int n = 0; n < kFftSize; ++n) {
        int r = 0;
        for (int b = 0; b < bits; ++b)
            if (n & (1 << b)) r |= 1 << (bits - 1 - b);
        _bitReverse[static_cast<size_t>(n)] = r;
    }
    _fft.resize(kFftSize);
    _power.assign(kFftSize, 0.0f);
    _noise.assign(kFftSize, 0.0f);
    _toggles.assign(kFftSize, 0.0f);
    _on.assign(kFftSize, 0);
    _rawRun.assign(kFftSize, 0);
    _hold.assign(kFftSize, 0.0f);
    _history.assign(static_cast<size_t>(kHistoryFrames) * kFftSize, 0.0f);
    const int half = kFftSize / 2;
    _firstBin = half - static_cast<int>(0.46 * kFftSize);
    _lastBin = half + static_cast<int>(0.46 * kFftSize);
}

CwSkimmer::~CwSkimmer() = default;

void CwSkimmer::Reset() {
    _buffer.clear();
    _channels.clear();
    _lines.clear();
    std::fill(_noise.begin(), _noise.end(), 0.0f);
    std::fill(_toggles.begin(), _toggles.end(), 0.0f);
    std::fill(_on.begin(), _on.end(), 0);
    std::fill(_rawRun.begin(), _rawRun.end(), 0);
    std::fill(_hold.begin(), _hold.end(), 0.0f);
    std::fill(_history.begin(), _history.end(), 0.0f);
    _historyPos = 0;
    _historyFilled = 0;
    _frames = 0;
}

int CwSkimmer::ActiveChannels() const { return static_cast<int>(_channels.size()); }

std::vector<SkimLine> CwSkimmer::TakeLines() {
    std::vector<SkimLine> out;
    out.swap(_lines);
    return out;
}

void CwSkimmer::Process(const float* i, const float* q, std::size_t count) {
    _buffer.reserve(_buffer.size() + count);
    for (std::size_t n = 0; n < count; ++n) _buffer.emplace_back(i[n], q[n]);
    while (_buffer.size() >= static_cast<size_t>(kFftSize)) {
        ProcessFrame();
        _buffer.erase(_buffer.begin(), _buffer.begin() + kHop);
    }
}

void CwSkimmer::ProcessFrame() {
    // Windowed samples in bit-reversed order, then the butterflies.
    for (int n = 0; n < kFftSize; ++n)
        _fft[static_cast<size_t>(_bitReverse[static_cast<size_t>(n)])] = _buffer[static_cast<size_t>(n)] * _window[static_cast<size_t>(n)];
    for (int len = 2; len <= kFftSize; len <<= 1) {
        const int halfLen = len / 2;
        const int step = kFftSize / len;
        for (int start = 0; start < kFftSize; start += len) {
            for (int k = 0; k < halfLen; ++k) {
                const std::complex<float> t = _twiddle[static_cast<size_t>(k * step)] * _fft[static_cast<size_t>(start + k + halfLen)];
                const std::complex<float> u = _fft[static_cast<size_t>(start + k)];
                _fft[static_cast<size_t>(start + k)] = u + t;
                _fft[static_cast<size_t>(start + k + halfLen)] = u - t;
            }
        }
    }
    // Shifted so index s runs from the lowest frequency (-fs/2) to the highest: offset = (s - N/2) * binHz.
    const int half = kFftSize / 2;
    for (int s = 0; s < kFftSize; ++s) _power[static_cast<size_t>(s)] = std::norm(_fft[static_cast<size_t>((s + half) % kFftSize)]);

    const bool learning = _frames < 150; // the first second or so: settle the noise levels quickly
    for (int s = _firstBin; s <= _lastBin; ++s) {
        const size_t idx = static_cast<size_t>(s);
        if (std::abs(s - half) < 5) { // the DC spike of the receiver is not a signal
            _on[idx] = 0;
            continue;
        }
        const float p = _power[idx];
        if (_noise[idx] <= 0.0f) _noise[idx] = p + 1e-12f;
        const float ratio = p / (_noise[idx] + 1e-20f);
        const bool raw = _on[idx] ? ratio > kOffRatio : ratio > kOnRatio;
        if (raw != static_cast<bool>(_on[idx])) {
            if (++_rawRun[idx] >= kDebounceFrames) {
                _on[idx] = raw ? 1 : 0;
                _rawRun[idx] = 0;
                _toggles[idx] += 1.0f;
            }
        } else {
            _rawRun[idx] = 0;
        }
        // The noise level learns only from quiet frames; under a signal it creeps up slowly instead (so a rise in the background
        // noise is followed in the end, while a key-down of a second or two barely moves it).
        if (learning || ratio < kOffRatio) _noise[idx] += (learning ? 0.05f : 0.01f) * (p - _noise[idx]);
        else _noise[idx] *= 1.0005f;
        _toggles[idx] *= kToggleDecay;
        _hold[idx] = std::max(p, _hold[idx] * 0.98f);
    }
    ++_frames;
    UpdateChannels();

    // Remember every bin's amplitude (its own and its neighbours' peak) for the last few seconds: a signal is only noticed after a few
    // key changes, and a new channel replays this so the start of the message is not lost.
    float* row = &_history[_historyPos * static_cast<size_t>(kFftSize)];
    for (int s = _firstBin + 1; s <= _lastBin - 1; ++s) {
        const size_t idx = static_cast<size_t>(s);
        row[idx] = std::sqrt(std::max({_power[idx - 1], _power[idx], _power[idx + 1]}));
    }
    _historyPos = (_historyPos + 1) % static_cast<size_t>(kHistoryFrames);
    if (_historyFilled < kHistoryFrames) ++_historyFilled;
}

void CwSkimmer::UpdateChannels() {
    const int half = kFftSize / 2;

    // New signals: a bin that keys on and off, is the strongest of its neighbours, and is not already followed.
    if (static_cast<int>(_channels.size()) < _maxChannels && _frames > 150) {
        for (int s = _firstBin + 2; s <= _lastBin - 2; ++s) {
            const size_t idx = static_cast<size_t>(s);
            if (_toggles[idx] < kSpawnToggles) continue;
            const float h = _hold[idx];
            if (h < _hold[idx - 1] || h < _hold[idx + 1] || h < _hold[idx - 2] || h < _hold[idx + 2]) continue;
            bool taken = false;
            for (const auto& c : _channels)
                if (std::abs(c->bin - s) <= 2) taken = true;
            if (taken) continue;
            auto channel = std::make_unique<Channel>(s);
            channel->lastOnFrame = _frames;
            channel->lastTextFrame = _frames;
            const size_t oldest = (_historyPos + static_cast<size_t>(kHistoryFrames - _historyFilled)) % static_cast<size_t>(kHistoryFrames);
            for (int k = 0; k < _historyFilled; ++k)
                FeedChannel(*channel, _history[((oldest + static_cast<size_t>(k)) % static_cast<size_t>(kHistoryFrames)) * static_cast<size_t>(kFftSize) + static_cast<size_t>(s)]);
            _channels.push_back(std::move(channel));
            if (static_cast<int>(_channels.size()) >= _maxChannels) break;
        }
    }

    const long long idleFrames = static_cast<long long>(kIdleSeconds / _frameSeconds);
    const long long gapFrames = static_cast<long long>(kLineGapSeconds / _frameSeconds);
    for (size_t index = 0; index < _channels.size();) {
        Channel& c = *_channels[index];
        const size_t b = static_cast<size_t>(c.bin);
        const float p0 = _power[b - 1], p1 = _power[b], p2 = _power[b + 1];
        const float env = std::max({p0, p1, p2});
        FeedChannel(c, std::sqrt(env));
        if (_on[b - 1] || _on[b] || _on[b + 1]) {
            c.lastOnFrame = _frames;
            const double w = p0 + p1 + p2;
            if (w > 0.0) {
                c.weightSum = c.weightSum * 0.995 + w;
                c.weightedOffset = c.weightedOffset * 0.995 + (static_cast<double>(p2) - static_cast<double>(p0));
            }
            const float snr = 10.0f * std::log10(std::max(env, 1e-20f) / std::max(_noise[b], 1e-20f));
            c.snrDb = snr > c.snrDb ? snr : c.snrDb - 0.005f; // the strength of the key-down peaks, easing off slowly
        }

        const bool idle = _frames - c.lastOnFrame > idleFrames;
        const bool paused = !c.text.empty() && _frames - c.lastTextFrame > gapFrames;
        if (idle || paused || c.text.size() >= kMaxLineChars) {
            CloseChannel(c);
            if (idle) {
                _channels.erase(_channels.begin() + static_cast<std::ptrdiff_t>(index));
                continue;
            }
        }
        ++index;
    }
    (void)half;
}

void CwSkimmer::FeedChannel(Channel& c, float amplitude) {
    c.scale = std::max(amplitude, c.scale * 0.9995f);
    const float level = std::min(1.0f, amplitude / std::max(c.scale, 1e-12f));
    const double step = 2.0 * std::numbers::pi * kPseudoToneHz / kPseudoRate;
    float audio[kSamplesPerFrame];
    for (int n = 0; n < kSamplesPerFrame; ++n) {
        audio[n] = level * static_cast<float>(std::sin(c.phase));
        c.phase += step;
    }
    if (c.phase > 2.0 * std::numbers::pi) c.phase = std::fmod(c.phase, 2.0 * std::numbers::pi);
    c.decoder.Process(audio, kSamplesPerFrame);
    const std::string decoded = c.decoder.TakeText();
    if (!decoded.empty()) {
        c.text += decoded;
        c.lastTextFrame = _frames;
    }
}

void CwSkimmer::CloseChannel(Channel& c) {
    const std::string text = Tidy(c.text);
    c.text.clear();
    if (!Plausible(text)) return;
    const double delta = c.weightSum > 0.0 ? std::clamp(c.weightedOffset / c.weightSum, -0.5, 0.5) : 0.0;
    SkimLine line;
    line.offsetHz = (static_cast<double>(c.bin) + delta - kFftSize / 2) * _binHz;
    line.text = text;
    line.wpm = c.decoder.Wpm();
    line.snrDb = c.snrDb;
    _lines.push_back(std::move(line));
}

} // namespace hl2::cw
