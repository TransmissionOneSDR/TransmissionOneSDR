#include "hl2/tci/tci_audio_stream.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <numbers>

namespace hl2::tci {

namespace {
constexpr int kSourceRate = 48000;

double BlackmanHarris(size_t n, size_t count) {
    const double x = 2.0 * std::numbers::pi * static_cast<double>(n) / static_cast<double>(count - 1);
    return 0.35875 - 0.48829 * std::cos(x) + 0.14128 * std::cos(2.0 * x) - 0.01168 * std::cos(3.0 * x);
}

float Clip1(float v) { return std::clamp(v, -1.0f, 1.0f); }
} // namespace

bool IsSupportedAudioRate(int hz) { return hz == 8000 || hz == 12000 || hz == 24000 || hz == 48000; }

int DefaultAudioSamplesPerBlock(int rateHz) {
    switch (rateHz) {
    case 48000: return 2048;
    case 24000: return 1024;
    case 12000: return 512;
    case 8000: return 256;
    default: return 2048;
    }
}

std::optional<TciSampleType> ParseAudioSampleType(const std::string& text) {
    std::string t;
    for (char c : text) t += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (t == "int16") return TciSampleType::Int16;
    if (t == "int24") return TciSampleType::Int24;
    if (t == "int32") return TciSampleType::Int32;
    if (t == "float32") return TciSampleType::Float32;
    return std::nullopt;
}

size_t BytesPerAudioSample(TciSampleType type) {
    switch (type) {
    case TciSampleType::Int16: return 2;
    case TciSampleType::Int24: return 3;
    case TciSampleType::Int32: return 4;
    case TciSampleType::Float32: return 4;
    }
    return 4;
}

void AppendAudioSamples(std::vector<uint8_t>& out, const float* mono, size_t n, TciSampleType type, int channels) {
    out.reserve(out.size() + n * static_cast<size_t>(channels) * BytesPerAudioSample(type));
    for (size_t i = 0; i < n; i++) {
        const float v = Clip1(mono[i]);
        for (int c = 0; c < channels; c++) {
            switch (type) {
            case TciSampleType::Int16: {
                const auto s = static_cast<int16_t>(std::lround(static_cast<double>(v) * 32767.0));
                out.push_back(static_cast<uint8_t>(s & 0xFF));
                out.push_back(static_cast<uint8_t>((s >> 8) & 0xFF));
                break;
            }
            case TciSampleType::Int24: {
                const auto s = static_cast<int32_t>(std::lround(static_cast<double>(v) * 8388607.0));
                out.push_back(static_cast<uint8_t>(s & 0xFF));
                out.push_back(static_cast<uint8_t>((s >> 8) & 0xFF));
                out.push_back(static_cast<uint8_t>((s >> 16) & 0xFF));
                break;
            }
            case TciSampleType::Int32: {
                const auto s = static_cast<int32_t>(std::llround(static_cast<double>(v) * 2147483647.0));
                for (int b = 0; b < 4; b++) out.push_back(static_cast<uint8_t>((static_cast<uint32_t>(s) >> (8 * b)) & 0xFF));
                break;
            }
            case TciSampleType::Float32: {
                const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
                out.insert(out.end(), p, p + sizeof(float));
                break;
            }
            }
        }
    }
}

AudioRateConverter::AudioRateConverter(int inputRateHz, int outputRateHz) : _inRate(inputRateHz), _outRate(outputRateHz) {
    _valid = inputRateHz == kSourceRate && IsSupportedAudioRate(outputRateHz);
    if (!_valid) return;
    _factor = _inRate / _outRate;
    if (_factor > 1) {
        const size_t count = static_cast<size_t>(32 * _factor + 1);
        const double fc = 0.5 / _factor * 0.92;
        const double mid = static_cast<double>(count - 1) / 2.0;
        double sum = 0.0;
        _taps.resize(count);
        for (size_t n = 0; n < count; n++) {
            const double t = static_cast<double>(n) - mid;
            const double sinc = t == 0.0 ? 2.0 * fc : std::sin(2.0 * std::numbers::pi * fc * t) / (std::numbers::pi * t);
            const double tap = sinc * BlackmanHarris(n, count);
            _taps[n] = static_cast<float>(tap);
            sum += tap;
        }
        for (float& tap : _taps) tap = static_cast<float>(tap / sum);
    }
    Reset();
}

void AudioRateConverter::Reset() {
    _delay.assign(_taps.size() * 2, 0.0f);
    _pos = 0;
    _phase = 0;
}

void AudioRateConverter::Process(const float* in, size_t n, std::vector<float>& out) {
    if (!_valid) return;
    if (_factor == 1) {
        out.insert(out.end(), in, in + n);
        return;
    }
    const size_t taps = _taps.size();
    for (size_t k = 0; k < n; k++) {
        _delay[_pos] = _delay[_pos + taps] = in[k];
        _pos = (_pos + 1) % taps;
        if (++_phase < _factor) continue;
        _phase = 0;
        float acc = 0.0f;
        const float* d = &_delay[_pos];
        for (size_t t = 0; t < taps; t++) acc += _taps[t] * d[t];
        out.push_back(acc);
    }
}

void AudioPacketizer::Configure(uint32_t receiver, int rateHz, TciSampleType type, int channels, int samplesPerBlock) {
    _receiver = receiver;
    _rate = rateHz;
    _type = type;
    _channels = channels == 1 ? 1 : 2;
    int values = samplesPerBlock <= 0 ? DefaultAudioSamplesPerBlock(rateHz) : samplesPerBlock;
    values = std::clamp(values, kMinAudioSamplesPerBlock, kMaxAudioSamplesPerBlock);
    values -= values % _channels; // whole frames only
    _valuesPerBlock = values;
    _pending.clear(); // a format change must not mix old-format samples into the next block
}

void AudioPacketizer::Process(const float* mono, size_t n, std::vector<std::vector<uint8_t>>& blocks) {
    _pending.insert(_pending.end(), mono, mono + n);
    const size_t framesPerBlock = static_cast<size_t>(_valuesPerBlock / _channels);
    size_t consumed = 0;
    while (_pending.size() - consumed >= framesPerBlock) {
        std::vector<uint8_t> data;
        AppendAudioSamples(data, _pending.data() + consumed, framesPerBlock, _type, _channels);
        blocks.push_back(BuildStreamBlockRaw(_receiver, static_cast<uint32_t>(_rate), _type, TciStreamType::RxAudio,
                                             static_cast<uint32_t>(_channels), static_cast<uint32_t>(_valuesPerBlock),
                                             data.data(), data.size()));
        consumed += framesPerBlock;
    }
    if (consumed > 0) _pending.erase(_pending.begin(), _pending.begin() + static_cast<std::ptrdiff_t>(consumed));
}

} // namespace hl2::tci
