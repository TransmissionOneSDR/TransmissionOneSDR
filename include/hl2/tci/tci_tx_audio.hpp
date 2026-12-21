#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

#include "hl2/tci/tci_iq_stream.hpp"

// Audio FROM a remote client TO the transmitter (TCI TX_AUDIO_STREAM), 2026-09-19.
// Everything here treats its input as untrusted network data: a malformed block
// is rejected whole, never partially used, and can never over-read.
namespace hl2::tci {

enum class TxAudioError {
    None,
    TooShort,        // smaller than the 64-byte header
    WrongType,       // not TX_AUDIO_STREAM
    WrongReceiver,   // only transceiver 0 transmits
    BadRate,         // not 8/12/24/48 kHz
    BadFormat,       // unknown sample type
    BadChannels,     // not 1 or 2
    BadLength,       // length field zero, not a whole number of frames, or too large
    SizeMismatch,    // header length doesn't match the bytes actually present
};

struct ParsedTxAudio {
    TxAudioError error = TxAudioError::None;
    int sampleRate = 0;
    std::vector<float> mono; // channels averaged, every sample clamped to [-1, 1], NaN/Inf -> 0
};

/// Validates and decodes one binary TX_AUDIO_STREAM block. `error != None` means
/// the whole block was rejected and `mono` is empty.
[[nodiscard]] ParsedTxAudio ParseTxAudioBlock(const uint8_t* data, size_t size);

/// 8/12/24 kHz -> 48 kHz for real audio (48 kHz passes through unchanged): zero-stuff
/// by the factor and low-pass with the same Blackman-Harris design as the receive-side
/// converters (-6 dB point at 92% of the input Nyquist, ~90 dB image rejection, unity
/// passband gain). State carries across calls, so how a stream is split into blocks
/// never changes the output.
class AudioUpsampler {
public:
    explicit AudioUpsampler(int inputRateHz);
    [[nodiscard]] bool Valid() const { return _valid; }
    [[nodiscard]] int InputRate() const { return _inRate; }
    void Reset();
    void Process(const float* in, size_t n, std::vector<float>& out48k);

private:
    bool _valid = false;
    int _inRate;
    int _factor = 1;
    std::vector<float> _taps;  // length 32*factor+1, gain = factor
    std::vector<float> _delay; // last taps-per-phase input samples, doubled circular buffer
    size_t _pos = 0;
    size_t _perPhase = 0;
};

/// Thread-safe hand-off from the network thread (producer) to the microphone
/// callback (consumer, a real-time audio thread). Bounded: if the producer runs
/// ahead, the OLDEST audio is dropped so latency cannot grow; if it falls behind,
/// the consumer gets silence - never repeated or stale audio.
class RemoteTxAudioBuffer {
public:
    explicit RemoteTxAudioBuffer(size_t maxSamples = 19'200 /* 400 ms at 48 kHz */) : _max(maxSamples) {}

    /// Returns how many samples were dropped to stay within the bound.
    size_t Push(const float* samples, size_t n);
    /// Always writes exactly `n` samples; missing ones are zero. Returns how many were real.
    size_t Pull(float* out, size_t n);
    void Clear();
    [[nodiscard]] size_t Buffered() const;

private:
    mutable std::mutex _mutex;
    std::vector<float> _data;
    size_t _head = 0; // index of the oldest sample
    size_t _max;
};

} // namespace hl2::tci
