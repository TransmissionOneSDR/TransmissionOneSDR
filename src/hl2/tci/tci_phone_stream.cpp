#include "hl2/tci/tci_phone_stream.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

#include <opus.h>

namespace hl2::tci {

namespace {

constexpr size_t kRxFrame = kOpusRxRate / 50; // 20 ms

void Fft(std::vector<float>& re, std::vector<float>& im) {
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; i++) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double angle = -2.0 * std::numbers::pi / static_cast<double>(len);
        const float wr = static_cast<float>(std::cos(angle)), wi = static_cast<float>(std::sin(angle));
        for (size_t i = 0; i < n; i += len) {
            float cr = 1.0f, ci = 0.0f;
            for (size_t k = 0; k < len / 2; k++) {
                const size_t a = i + k, b = a + len / 2;
                const float tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] += tr;
                im[a] += ti;
                const float next = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = next;
            }
        }
    }
}

} // namespace

OpusRxEncoder::OpusRxEncoder() {
    int error = 0;
    _encoder = opus_encoder_create(kOpusRxRate, 1, OPUS_APPLICATION_AUDIO, &error);
    if (_encoder) opus_encoder_ctl(_encoder, OPUS_SET_BITRATE(32000));
}

OpusRxEncoder::~OpusRxEncoder() {
    if (_encoder) opus_encoder_destroy(_encoder);
}

void OpusRxEncoder::Reset() {
    _pending.clear();
    if (_encoder) opus_encoder_ctl(_encoder, OPUS_RESET_STATE);
}

void OpusRxEncoder::Process(const float* mono, size_t n, std::vector<std::vector<uint8_t>>& packets) {
    if (!_encoder) return;
    _pending.insert(_pending.end(), mono, mono + n);
    size_t used = 0;
    std::array<uint8_t, 1500> out{};
    for (; _pending.size() - used >= kRxFrame; used += kRxFrame) {
        const int bytes = opus_encode_float(_encoder, _pending.data() + used, static_cast<int>(kRxFrame), out.data(),
                                            static_cast<opus_int32>(out.size()));
        if (bytes > 0) packets.emplace_back(out.begin(), out.begin() + bytes);
    }
    _pending.erase(_pending.begin(), _pending.begin() + static_cast<std::ptrdiff_t>(used));
}

OpusTxDecoder::OpusTxDecoder() {
    int error = 0;
    _decoder = opus_decoder_create(kOpusTxRate, 1, &error);
}

OpusTxDecoder::~OpusTxDecoder() {
    if (_decoder) opus_decoder_destroy(_decoder);
}

std::vector<float> OpusTxDecoder::Decode(const uint8_t* data, size_t size) {
    if (!_decoder || data == nullptr || size == 0 || size > 1500) return {};
    std::vector<float> pcm(kOpusTxRate * 120 / 1000); // the longest packet Opus allows
    const int n = opus_decode_float(_decoder, data, static_cast<opus_int32>(size), pcm.data(), static_cast<int>(pcm.size()), 0);
    pcm.resize(n > 0 ? static_cast<size_t>(n) : 0);
    return pcm;
}

SpectrumLines::SpectrumLines() : _window(kSpectrumBins), _re(kSpectrumBins), _im(kSpectrumBins), _avg(kSpectrumBins, -120.0f) {
    for (size_t k = 0; k < kSpectrumBins; k++) {
        _window[k] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(k) / (kSpectrumBins - 1)));
    }
}

void SpectrumLines::Reset() {
    std::fill(_avg.begin(), _avg.end(), -120.0f);
    _fill = 0;
    _first = true;
}

void SpectrumLines::Process(const float* iq, size_t pairs, int64_t nowMs, std::vector<std::vector<uint8_t>>& lines) {
    for (size_t p = 0; p < pairs; p++) {
        _re[_fill] = iq[2 * p] * _window[_fill];
        _im[_fill] = iq[2 * p + 1] * _window[_fill];
        if (++_fill < kSpectrumBins) continue;
        _fill = 0;
        Fft(_re, _im);
        constexpr float kScale = static_cast<float>(kSpectrumBins) * static_cast<float>(kSpectrumBins);
        for (size_t k = 0; k < kSpectrumBins; k++) {
            const size_t src = (k + kSpectrumBins / 2) % kSpectrumBins;
            const float db = 10.0f * std::log10((_re[src] * _re[src] + _im[src] * _im[src]) / kScale + 1e-12f);
            _avg[k] = _avg[k] < -119.0f ? db : _avg[k] * 0.6f + db * 0.4f;
        }
        // Every block is averaged in; only some are sent.
        if (!_first && nowMs - _lastLineMs < 50) continue;
        _first = false;
        _lastLineMs = nowMs;
        auto& line = lines.emplace_back(kSpectrumBins);
        for (size_t k = 0; k < kSpectrumBins; k++) {
            line[k] = static_cast<uint8_t>(std::clamp((_avg[k] + 150.0f) * (255.0f / 150.0f), 0.0f, 255.0f));
        }
    }
}

} // namespace hl2::tci
