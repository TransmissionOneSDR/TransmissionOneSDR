#include "hl2/tci/tci_tx_audio.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

#include "hl2/tci/tci_audio_stream.hpp"

namespace hl2::tci {

namespace {
constexpr uint32_t kMaxValuesPerBlock = kTciStreamMaxDataBytes; // even 1-byte samples could not exceed this
constexpr int kOutRate = 48000;

uint32_t ReadU32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

double BlackmanHarris(size_t n, size_t count) {
    const double x = 2.0 * std::numbers::pi * static_cast<double>(n) / static_cast<double>(count - 1);
    return 0.35875 - 0.48829 * std::cos(x) + 0.14128 * std::cos(2.0 * x) - 0.01168 * std::cos(3.0 * x);
}

float Sanitize(double v) {
    if (!std::isfinite(v)) return 0.0f;
    return static_cast<float>(std::clamp(v, -1.0, 1.0));
}
} // namespace

ParsedTxAudio ParseTxAudioBlock(const uint8_t* data, size_t size) {
    ParsedTxAudio out;
    auto fail = [&](TxAudioError e) { out.error = e; out.mono.clear(); return out; };

    if (data == nullptr || size < kTciStreamHeaderBytes) return fail(TxAudioError::TooShort);
    const uint32_t receiver = ReadU32(data + 0);
    const uint32_t rate = ReadU32(data + 4);
    const uint32_t format = ReadU32(data + 8);
    const uint32_t length = ReadU32(data + 20);
    const uint32_t type = ReadU32(data + 24);
    const uint32_t channels = ReadU32(data + 28);

    if (type != static_cast<uint32_t>(TciStreamType::TxAudio)) return fail(TxAudioError::WrongType);
    if (receiver != 0) return fail(TxAudioError::WrongReceiver);
    if (!IsSupportedAudioRate(static_cast<int>(rate))) return fail(TxAudioError::BadRate);
    if (format > static_cast<uint32_t>(TciSampleType::Float32)) return fail(TxAudioError::BadFormat);
    if (channels != 1 && channels != 2) return fail(TxAudioError::BadChannels);
    if (length == 0 || length > kMaxValuesPerBlock || length % channels != 0) return fail(TxAudioError::BadLength);

    const auto type_ = static_cast<TciSampleType>(format);
    const size_t bytesPer = BytesPerAudioSample(type_);
    const size_t payload = size - kTciStreamHeaderBytes;
    // Checked in this order and without overflow: length <= 16384 and bytesPer <= 4 keep the product small.
    if (static_cast<size_t>(length) * bytesPer != payload || payload > kTciStreamMaxDataBytes) return fail(TxAudioError::SizeMismatch);

    const uint8_t* p = data + kTciStreamHeaderBytes;
    const size_t frames = length / channels;
    out.sampleRate = static_cast<int>(rate);
    out.mono.reserve(frames);
    for (size_t f = 0; f < frames; f++) {
        double sum = 0.0;
        for (uint32_t c = 0; c < channels; c++) {
            const size_t idx = f * channels + c;
            double v = 0.0;
            switch (type_) {
            case TciSampleType::Int16: {
                int16_t s;
                std::memcpy(&s, p + idx * 2, 2);
                v = static_cast<double>(s) / 32768.0;
                break;
            }
            case TciSampleType::Int24: {
                const uint8_t* q = p + idx * 3;
                int32_t s = static_cast<int32_t>(q[0]) | (static_cast<int32_t>(q[1]) << 8) | (static_cast<int32_t>(q[2]) << 16);
                if (s & 0x800000) s |= ~0xFFFFFF; // sign-extend
                v = static_cast<double>(s) / 8388608.0;
                break;
            }
            case TciSampleType::Int32: {
                int32_t s;
                std::memcpy(&s, p + idx * 4, 4);
                v = static_cast<double>(s) / 2147483648.0;
                break;
            }
            case TciSampleType::Float32: {
                float s;
                std::memcpy(&s, p + idx * 4, 4);
                v = static_cast<double>(s);
                break;
            }
            }
            sum += v;
        }
        out.mono.push_back(Sanitize(sum / channels));
    }
    return out;
}

AudioUpsampler::AudioUpsampler(int inputRateHz) : _inRate(inputRateHz) {
    _valid = IsSupportedAudioRate(inputRateHz);
    if (!_valid) return;
    _factor = kOutRate / inputRateHz;
    if (_factor > 1) {
        const size_t count = static_cast<size_t>(32 * _factor + 1);
        const double fc = 0.5 / _factor * 0.92; // cycles per OUTPUT sample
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
        // Zero-stuffing by L divides the level by L, so the filter's DC gain must be L.
        for (float& tap : _taps) tap = static_cast<float>(tap / sum * _factor);
        _perPhase = (count + static_cast<size_t>(_factor) - 1) / static_cast<size_t>(_factor);
    }
    Reset();
}

void AudioUpsampler::Reset() {
    _delay.assign(std::max<size_t>(_perPhase, 1) * 2, 0.0f);
    _pos = 0;
}

void AudioUpsampler::Process(const float* in, size_t n, std::vector<float>& out48k) {
    if (!_valid) return;
    if (_factor == 1) {
        out48k.insert(out48k.end(), in, in + n);
        return;
    }
    const size_t L = static_cast<size_t>(_factor);
    for (size_t k = 0; k < n; k++) {
        // Newest sample at index _pos (and its doubled copy), older ones follow it going forward.
        _delay[_pos] = _delay[_pos + _perPhase] = in[k];
        // For each of the L output phases, sum the taps that line up with real (non-zero) inputs.
        for (size_t m = 0; m < L; m++) {
            float acc = 0.0f;
            for (size_t j = 0; j < _perPhase; j++) {
                const size_t tapIndex = m + j * L;
                if (tapIndex >= _taps.size()) break;
                // j = 0 is the newest input; j = 1 the one before it, and so on.
                const size_t di = (_pos + _perPhase - j) % _perPhase;
                acc += _taps[tapIndex] * _delay[di];
            }
            out48k.push_back(acc);
        }
        _pos = (_pos + 1) % _perPhase;
    }
}

size_t RemoteTxAudioBuffer::Push(const float* samples, size_t n) {
    std::lock_guard lock(_mutex);
    size_t dropped = 0;
    if (n >= _max) { // one push bigger than the whole buffer: keep only the newest _max
        dropped = (_data.size() - _head) + (n - _max);
        _data.assign(samples + (n - _max), samples + n);
        _head = 0;
        return dropped;
    }
    _data.insert(_data.end(), samples, samples + n);
    const size_t live = _data.size() - _head;
    if (live > _max) {
        dropped = live - _max;
        _head += dropped; // drop the oldest
    }
    // Compact occasionally so the vector doesn't grow without bound.
    if (_head > 4096 && _head * 2 > _data.size()) {
        _data.erase(_data.begin(), _data.begin() + static_cast<std::ptrdiff_t>(_head));
        _head = 0;
    }
    return dropped;
}

size_t RemoteTxAudioBuffer::Pull(float* out, size_t n) {
    std::lock_guard lock(_mutex);
    const size_t live = _data.size() - _head;
    const size_t take = std::min(n, live);
    if (take > 0) std::memcpy(out, _data.data() + _head, take * sizeof(float));
    if (take < n) std::memset(out + take, 0, (n - take) * sizeof(float)); // underrun -> silence
    _head += take;
    if (_head == _data.size()) {
        _data.clear();
        _head = 0;
    }
    return take;
}

void RemoteTxAudioBuffer::Clear() {
    std::lock_guard lock(_mutex);
    _data.clear();
    _head = 0;
}

size_t RemoteTxAudioBuffer::Buffered() const {
    std::lock_guard lock(_mutex);
    return _data.size() - _head;
}

} // namespace hl2::tci
