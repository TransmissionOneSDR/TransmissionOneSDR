#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// TCI binary streams (spec section 3.4, "Working with audio streams via TCI"),
// 2026-09-19 - the receiver IQ stream a phone/TCI client uses to draw its own
// spectrum and waterfall. Pure, Qt-free code so the framing and the decimator
// can be unit-tested exactly.
//
// Wire format of one block (little-endian, sent as ONE WebSocket binary
// message): a 64-byte header of sixteen uint32 fields, then the sample data.
//
//   receiver, sample_rate, format, codec(0), crc(0), length, type, channels,
//   reserv[8] (0)
//
// `length` is the number of REAL samples in the data field (so a complex IQ
// block of N samples has length 2N), and the data field is at most 16384 bytes.
// For IQ_STREAM the data is interleaved I,Q pairs, format FLOAT32, channels 2.
namespace hl2::tci {

inline constexpr size_t kTciStreamHeaderBytes = 64;
inline constexpr size_t kTciStreamMaxDataBytes = 16384;

enum class TciStreamType : uint32_t { Iq = 0, RxAudio = 1, TxAudio = 2, TxChrono = 3, LineOut = 4 };
enum class TciSampleType : uint32_t { Int16 = 0, Int24 = 1, Int32 = 2, Float32 = 3 };

/// One complete block from already-encoded sample bytes: header + `byteCount`
/// bytes of data. `length` is the header's length field (number of REAL
/// samples, all channels counted). byteCount must not exceed
/// kTciStreamMaxDataBytes (throws std::length_error). Used for the audio
/// stream, whose sample type varies (int16/int24/int32/float32).
[[nodiscard]] std::vector<uint8_t> BuildStreamBlockRaw(
    uint32_t receiver, uint32_t sampleRate, TciSampleType format, TciStreamType type, uint32_t channels,
    uint32_t length, const uint8_t* data, size_t byteCount);

/// One complete block: header + `floatCount` float32 samples. floatCount must
/// keep the data within kTciStreamMaxDataBytes (throws std::length_error).
[[nodiscard]] std::vector<uint8_t> BuildStreamBlock(
    uint32_t receiver, uint32_t sampleRate, TciSampleType format, TciStreamType type, uint32_t channels,
    const float* data, size_t floatCount);

/// Turns raw wire-rate complex IQ into TCI IQ_STREAM blocks at a chosen output
/// rate. Rates supported are 48000, 96000 and 192000 kHz that divide the wire
/// rate exactly (the spec also lists 384000, which would need up-sampling and is
/// refused rather than faked). Decimation uses a linear-phase windowed-sinc FIR
/// (Blackman-Harris, ~90 dB stop band) whose state carries across calls, so
/// splitting the input into different chunk sizes gives bit-identical output.
///
/// The FIR's -6 dB point sits at 92% of the output Nyquist, so the outer few
/// percent of the band rolls off - fine for a spectrum display, not a claim of
/// brick-wall response.
class IqStreamEncoder {
public:
    IqStreamEncoder(uint32_t receiver, int wireSampleRate);

    [[nodiscard]] static bool IsSupportedOutputRate(int wireSampleRate, int outputRate);

    /// False (and no change) if `outputRate` isn't supported. Resets the filter.
    bool SetOutputRate(int outputRate);
    [[nodiscard]] int OutputRate() const { return _outputRate; }
    [[nodiscard]] int WireRate() const { return _wireRate; }

    /// Drops filter history and any partial block (call when a stream starts).
    void Reset();

    /// Feeds `n` complex samples and appends every block that is now complete.
    /// Everything produced by this call is emitted before returning (partial
    /// final blocks included), so latency stays within one input chunk.
    void Process(const float* i, const float* q, size_t n, std::vector<std::vector<uint8_t>>& blocks);

private:
    void Configure();

    uint32_t _receiver;
    int _wireRate;
    int _outputRate;
    int _factor = 1;
    std::vector<float> _taps;   // FIR coefficients, empty when _factor == 1
    std::vector<float> _delayI; // doubled circular delay lines (see Process)
    std::vector<float> _delayQ;
    std::vector<float> _pending;   // interleaved I,Q awaiting packing; kept between calls so the receive path does not allocate 16 KB per buffer
    size_t _pos = 0;
    int _phase = 0;
};

} // namespace hl2::tci
