#include "hl2/tci/tci_iq_stream.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <stdexcept>

namespace hl2::tci {

namespace {
// Four-term Blackman-Harris window, ~92 dB side lobes.
double BlackmanHarris(size_t n, size_t count) {
    const double x = 2.0 * std::numbers::pi * static_cast<double>(n) / static_cast<double>(count - 1);
    return 0.35875 - 0.48829 * std::cos(x) + 0.14128 * std::cos(2.0 * x) - 0.01168 * std::cos(3.0 * x);
}

void PutU32(uint8_t* dst, uint32_t value) { std::memcpy(dst, &value, sizeof(value)); } // little-endian host (x86/ARM Windows)
} // namespace

std::vector<uint8_t> BuildStreamBlockRaw(
    uint32_t receiver, uint32_t sampleRate, TciSampleType format, TciStreamType type, uint32_t channels,
    uint32_t length, const uint8_t* data, size_t byteCount) {
    if (byteCount > kTciStreamMaxDataBytes) throw std::length_error("TCI stream block exceeds 16384 data bytes");

    std::vector<uint8_t> block(kTciStreamHeaderBytes + byteCount, 0);
    uint8_t* h = block.data();
    PutU32(h + 0, receiver);
    PutU32(h + 4, sampleRate);
    PutU32(h + 8, static_cast<uint32_t>(format));
    PutU32(h + 12, 0); // codec: not implemented, always 0
    PutU32(h + 16, 0); // crc: not implemented, always 0
    PutU32(h + 20, length); // length: number of REAL samples
    PutU32(h + 24, static_cast<uint32_t>(type));
    PutU32(h + 28, channels);
    // h[32..63] reserv[8] stays zero
    if (byteCount > 0) std::memcpy(h + kTciStreamHeaderBytes, data, byteCount);
    return block;
}

std::vector<uint8_t> BuildStreamBlock(
    uint32_t receiver, uint32_t sampleRate, TciSampleType format, TciStreamType type, uint32_t channels,
    const float* data, size_t floatCount) {
    return BuildStreamBlockRaw(receiver, sampleRate, format, type, channels, static_cast<uint32_t>(floatCount),
                               reinterpret_cast<const uint8_t*>(data), floatCount * sizeof(float));
}

IqStreamEncoder::IqStreamEncoder(uint32_t receiver, int wireSampleRate)
    : _receiver(receiver), _wireRate(wireSampleRate), _outputRate(48000) {
    if (!IsSupportedOutputRate(_wireRate, _outputRate)) _outputRate = _wireRate; // e.g. a 48k wire: only 48k is possible
    Configure();
}

bool IqStreamEncoder::IsSupportedOutputRate(int wireSampleRate, int outputRate) {
    if (outputRate != 48000 && outputRate != 96000 && outputRate != 192000) return false;
    if (outputRate > wireSampleRate) return false;      // would need up-sampling
    return wireSampleRate % outputRate == 0;            // exact integer decimation only
}

bool IqStreamEncoder::SetOutputRate(int outputRate) {
    if (!IsSupportedOutputRate(_wireRate, outputRate)) return false;
    _outputRate = outputRate;
    Configure();
    return true;
}

void IqStreamEncoder::Configure() {
    _factor = _wireRate / _outputRate;
    _taps.clear();
    if (_factor > 1) {
        const size_t count = static_cast<size_t>(32 * _factor + 1); // odd length -> linear phase, integer group delay
        const double fc = 0.5 / _factor * 0.92;                     // cycles per input sample, -6 dB point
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
        for (float& tap : _taps) tap = static_cast<float>(tap / sum); // unity gain at DC
    }
    Reset();
}

void IqStreamEncoder::Reset() {
    const size_t history = _taps.size();
    _delayI.assign(history * 2, 0.0f);
    _delayQ.assign(history * 2, 0.0f);
    _pos = 0;
    _phase = 0;
}

void IqStreamEncoder::Process(const float* i, const float* q, size_t n, std::vector<std::vector<uint8_t>>& blocks) {
    constexpr size_t kMaxFloatsPerBlock = kTciStreamMaxDataBytes / sizeof(float);
    std::vector<float>& pending = _pending; // interleaved I,Q (member: capacity is reused across calls; always flushed empty below)
    pending.clear();
    pending.reserve(kMaxFloatsPerBlock);
    const auto emit = [&](bool force) {
        while (pending.size() >= kMaxFloatsPerBlock || (force && !pending.empty())) {
            const size_t take = std::min(pending.size(), kMaxFloatsPerBlock);
            blocks.push_back(BuildStreamBlock(_receiver, static_cast<uint32_t>(_outputRate), TciSampleType::Float32,
                                              TciStreamType::Iq, 2, pending.data(), take));
            pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(take));
        }
    };

    if (_factor == 1) {
        for (size_t k = 0; k < n; k++) {
            pending.push_back(i[k]);
            pending.push_back(q[k]);
            if (pending.size() >= kMaxFloatsPerBlock) emit(false);
        }
        emit(true);
        return;
    }

    const size_t taps = _taps.size();
    for (size_t k = 0; k < n; k++) {
        // Doubled circular delay line: writing each sample at _pos and _pos+taps
        // keeps the most recent `taps` samples contiguous starting at _pos+1.
        _delayI[_pos] = _delayI[_pos + taps] = i[k];
        _delayQ[_pos] = _delayQ[_pos + taps] = q[k];
        _pos = (_pos + 1) % taps;
        if (++_phase < _factor) continue;
        _phase = 0;

        // Oldest sample is at _pos, newest at _pos+taps-1; taps are symmetric so
        // the orientation of the dot product doesn't matter.
        float accI = 0.0f, accQ = 0.0f;
        const float* di = &_delayI[_pos];
        const float* dq = &_delayQ[_pos];
        for (size_t t = 0; t < taps; t++) {
            accI += _taps[t] * di[t];
            accQ += _taps[t] * dq[t];
        }
        pending.push_back(accI);
        pending.push_back(accQ);
        if (pending.size() >= kMaxFloatsPerBlock) emit(false);
    }
    emit(true);
}

} // namespace hl2::tci
