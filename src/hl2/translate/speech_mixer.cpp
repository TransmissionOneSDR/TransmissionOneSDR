#include "hl2/translate/speech_mixer.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::translate {

SpeechMixer::SpeechMixer(int sampleRateHz, int maxQueuedSeconds)
    : _rate(sampleRateHz), _maxQueued(static_cast<std::size_t>(sampleRateHz) * static_cast<std::size_t>(std::max(1, maxQueuedSeconds))) {}

void SpeechMixer::Push(std::span<const float> speech) {
    if (speech.empty()) return;
    std::lock_guard lock(_mutex);
    // Compact the consumed part of the queue once it is large.
    if (_readPos > 0 && _readPos >= _queue.size() / 2) {
        _queue.erase(_queue.begin(), _queue.begin() + static_cast<std::ptrdiff_t>(_readPos));
        _readPos = 0;
    }
    const std::size_t room = _maxQueued > (_queue.size() - _readPos) ? _maxQueued - (_queue.size() - _readPos) : 0;
    const std::size_t take = std::min(room, speech.size());
    _queue.insert(_queue.end(), speech.begin(), speech.begin() + static_cast<std::ptrdiff_t>(take));
    _queued.store(_queue.size() - _readPos);
}

void SpeechMixer::Clear() {
    std::lock_guard lock(_mutex);
    _queue.clear();
    _readPos = 0;
    _queued.store(0);
}

// Transparent below 0.9, then rolls off smoothly towards 1.0, so a loud voice is not hard-clipped.
static float SoftLimit(float x) {
    constexpr float kKnee = 0.9f;
    const float magnitude = std::abs(x);
    if (magnitude <= kKnee) return x;
    const float limited = kKnee + (1.0f - kKnee) * std::tanh((magnitude - kKnee) / (1.0f - kKnee));
    return x < 0.0f ? -limited : limited;
}

void SpeechMixer::MixInto(std::span<float> receive) {
    if (receive.empty()) return;

    // Take what we need from the queue.
    std::size_t got = 0;
    if (_queued.load() > 0) {
        std::lock_guard lock(_mutex);
        const std::size_t available = _queue.size() - _readPos;
        got = std::min(available, receive.size());
        _scratch.assign(_queue.begin() + static_cast<std::ptrdiff_t>(_readPos),
                        _queue.begin() + static_cast<std::ptrdiff_t>(_readPos + got));
        _readPos += got;
        if (_readPos == _queue.size()) {
            _queue.clear();
            _readPos = 0;
        }
        _queued.store(_queue.size() - _readPos);
    }

    const bool moreQueued = _queued.load() > 0; // speech still waiting after this block's share was taken
    const float duckedGain = 1.0f - std::clamp(_duckAmount.load(), 0.0f, 1.0f);
    const std::size_t holdMax = static_cast<std::size_t>(_rate * 0.25); // stay turned down through short pauses

    // Smooth the radio level: down in about 30 ms, back up in about 400 ms.
    const float downStep = 1.0f / (0.030f * static_cast<float>(_rate));
    const float upStep = 1.0f / (0.400f * static_cast<float>(_rate));
    const float gain = _voiceGain.load();

    if (got == 0 && !moreQueued && _holdSamples == 0 && _duck >= 0.9999f) return; // nothing to do: leave the audio untouched

    for (std::size_t i = 0; i < receive.size(); ++i) {
        const bool voiceNow = i < got;
        if (voiceNow || moreQueued) _holdSamples = holdMax;
        const float target = _holdSamples > 0 ? duckedGain : 1.0f;
        if (!voiceNow && !moreQueued && _holdSamples > 0) --_holdSamples;

        if (_duck > target) _duck = std::max(target, _duck - downStep);
        else if (_duck < target) _duck = std::min(target, _duck + upStep);
        const float voice = voiceNow ? _scratch[i] * gain : 0.0f;
        receive[i] = SoftLimit(receive[i] * _duck + voice);
    }
}

} // namespace hl2::translate
