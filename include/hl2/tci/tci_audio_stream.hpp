#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "hl2/tci/tci_iq_stream.hpp"

// TCI receiver audio stream (spec section 3.4, RX_AUDIO_STREAM), 2026-09-19 -
// the demodulated audio a phone/TCI client plays back. Pure, Qt-free code so
// the rate conversion, sample formatting and packetizing can be tested exactly.
//
// The app's receiver audio is real, mono, 48 kHz float. A client chooses, for
// itself: the rate (8/12/24/48 kHz), the sample type (int16/int24/int32/float32,
// default float32), the channel count (1 or 2, default 2) and the block size.
// Two channels means the mono signal duplicated into L and R. (The spec sends a
// complex I/Q pair instead for DIGL/DIGU with 2 channels; that is not
// implemented - a client that wants the complex signal should use the IQ stream.)
namespace hl2::tci {

/// 8000, 12000, 24000 or 48000 Hz - each divides the 48 kHz source exactly.
[[nodiscard]] bool IsSupportedAudioRate(int hz);

/// Default values per packet for a rate (spec: 48k->2048, 24k->1024, 12k->512, 8k->256).
[[nodiscard]] int DefaultAudioSamplesPerBlock(int rateHz);

/// Spec range for AUDIO_STREAM_SAMPLES.
inline constexpr int kMinAudioSamplesPerBlock = 100;
inline constexpr int kMaxAudioSamplesPerBlock = 2048;

/// "int16"/"int24"/"int32"/"float32" (case-insensitive), else nullopt.
[[nodiscard]] std::optional<TciSampleType> ParseAudioSampleType(const std::string& text);

[[nodiscard]] size_t BytesPerAudioSample(TciSampleType type);

/// Appends `n` mono samples in `type`, each repeated `channels` times (interleaved).
/// Values outside [-1, 1] are clipped, never wrapped.
void AppendAudioSamples(std::vector<uint8_t>& out, const float* mono, size_t n, TciSampleType type, int channels);

/// 48 kHz -> 24/12/8 kHz for real audio: the same Blackman-Harris windowed-sinc
/// design as the IQ decimator (~90 dB stop band, -6 dB point at 92% of the
/// output Nyquist), state carried across calls so chunking never changes the
/// output. A 48 kHz -> 48 kHz "conversion" is a plain copy.
class AudioRateConverter {
public:
    AudioRateConverter(int inputRateHz, int outputRateHz);

    [[nodiscard]] bool Valid() const { return _valid; }
    [[nodiscard]] int OutputRate() const { return _outRate; }
    void Reset();
    void Process(const float* in, size_t n, std::vector<float>& out);

private:
    bool _valid = false;
    int _inRate;
    int _outRate;
    int _factor = 1;
    std::vector<float> _taps;
    std::vector<float> _delay; // doubled circular delay line
    size_t _pos = 0;
    int _phase = 0;
};

/// Accumulates one client's mono samples (already at that client's rate) and
/// emits fixed-size RX_AUDIO_STREAM blocks in that client's format. `length` in
/// the header counts every real sample across channels, as the spec's
/// AUDIO_STREAM_SAMPLES does; a partial block waits for more samples.
class AudioPacketizer {
public:
    /// samplesPerBlock <= 0 means the default for `rateHz`. Values are clamped to
    /// the spec's 100-2048 and rounded down to a multiple of `channels`.
    void Configure(uint32_t receiver, int rateHz, TciSampleType type, int channels, int samplesPerBlock);
    void Reset() { _pending.clear(); }

    [[nodiscard]] int ValuesPerBlock() const { return _valuesPerBlock; }
    void Process(const float* mono, size_t n, std::vector<std::vector<uint8_t>>& blocks);

private:
    uint32_t _receiver = 0;
    int _rate = 48000;
    TciSampleType _type = TciSampleType::Float32;
    int _channels = 2;
    int _valuesPerBlock = 2048;
    std::vector<float> _pending; // mono samples not yet emitted
};

} // namespace hl2::tci
