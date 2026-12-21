#pragma once

#include <atomic>
#include <cstddef>
#include <mutex>
#include <span>
#include <vector>

namespace hl2::translate {

/// Mixes spoken (synthesised) audio into the receive audio on its way to the speaker, and turns the radio down while
/// the voice is speaking ("ducking"), so the translation can be heard over the original signal.
///
/// Push() is called from the speech worker thread; MixInto() from the real-time receive thread. Both are short: the
/// receive thread only copies out what it needs under a brief lock.
class SpeechMixer {
public:
    explicit SpeechMixer(int sampleRateHz = 48000, int maxQueuedSeconds = 30);

    /// Queues speech (mono, at the mixer's sample rate). The queue is capped (30 s by default); the excess is dropped.
    void Push(std::span<const float> speech);
    /// Discards anything queued.
    void Clear();

    /// Voice level (0..3, 1 = the normalised level the speaker produces).
    void SetVoiceGain(float gain) { _voiceGain.store(gain); }
    /// How far the radio is turned down while speaking: 0 = not at all, 1 = silent.
    void SetDuckAmount(float amount) { _duckAmount.store(amount); }

    /// True while speech is queued or the radio is still recovering from being turned down.
    [[nodiscard]] bool Active() const { return _queued.load() > 0 || _holdSamples > 0 || _duck < 0.999f; }
    [[nodiscard]] std::size_t QueuedSamples() const { return _queued.load(); }

    /// Adds the queued speech to `receive` (in place) and ducks it. Receive thread only.
    void MixInto(std::span<float> receive);

private:
    int _rate;
    std::size_t _maxQueued;
    std::mutex _mutex;
    std::vector<float> _queue;      // front is at _readPos
    std::size_t _readPos = 0;
    std::atomic<std::size_t> _queued{0};
    std::atomic<float> _voiceGain{1.0f};
    std::atomic<float> _duckAmount{0.7f};

    // Receive thread only.
    float _duck = 1.0f;             // current radio gain (1 = untouched)
    std::size_t _holdSamples = 0;   // keep ducked briefly after the voice stops
    std::vector<float> _scratch;
};

} // namespace hl2::translate
