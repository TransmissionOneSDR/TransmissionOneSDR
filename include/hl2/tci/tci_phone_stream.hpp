#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// Low-data streams for the phone app (2026-12-08). Private to this program: a client sends `nn_phone:1;`, is answered
// `nn_phone:opus,spectrum;`, and may then ask for them with `nn_opus:true;` and `nn_spec:rx,true;`. Other TCI software
// never asks, so it sees nothing new. Each is an ordinary TCI stream block with a private type number; the header's
// `length` is the number of data bytes.
//   100  receiver audio: one Opus packet (20 ms, 24 kHz mono)
//   101  transmit audio from the phone: one Opus packet (8 kHz mono)
//   102  one spectrum line: kSpectrumBins bytes, lowest frequency first, byte = (dB + 150) * 255 / 150
struct OpusEncoder;
struct OpusDecoder;

namespace hl2::tci {

inline constexpr uint32_t kStreamOpusRx = 100;
inline constexpr uint32_t kStreamOpusTx = 101;
inline constexpr uint32_t kStreamSpectrum = 102;
inline constexpr int kOpusRxRate = 24000;
inline constexpr int kOpusTxRate = 8000;
inline constexpr size_t kSpectrumBins = 1024;

class OpusRxEncoder {
public:
    OpusRxEncoder();
    ~OpusRxEncoder();
    OpusRxEncoder(const OpusRxEncoder&) = delete;
    OpusRxEncoder& operator=(const OpusRxEncoder&) = delete;
    void Reset();
    /// Takes mono samples at kOpusRxRate; appends one packet per complete 20 ms.
    void Process(const float* mono, size_t n, std::vector<std::vector<uint8_t>>& packets);

private:
    OpusEncoder* _encoder = nullptr;
    std::vector<float> _pending;
};

class OpusTxDecoder {
public:
    OpusTxDecoder();
    ~OpusTxDecoder();
    OpusTxDecoder(const OpusTxDecoder&) = delete;
    OpusTxDecoder& operator=(const OpusTxDecoder&) = delete;
    /// One packet to mono samples at kOpusTxRate. Empty if it is not a valid packet (the wire is untrusted).
    [[nodiscard]] std::vector<float> Decode(const uint8_t* data, size_t size);

private:
    OpusDecoder* _decoder = nullptr;
};

/// Interleaved I/Q to spectrum lines, the same sums the phone app did for itself: 1024-point Hann FFT, lightly averaged,
/// at most one line every 50 ms.
class SpectrumLines {
public:
    SpectrumLines();
    void Reset();
    void Process(const float* iq, size_t pairs, int64_t nowMs, std::vector<std::vector<uint8_t>>& lines);

private:
    std::vector<float> _window, _re, _im, _avg;
    size_t _fill = 0;
    int64_t _lastLineMs = 0;
    bool _first = true;
};

} // namespace hl2::tci
