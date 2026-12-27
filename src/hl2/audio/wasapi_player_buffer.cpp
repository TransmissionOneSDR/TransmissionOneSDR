// WasapiPlayer's queueing, rate conversion, clock matching and volume: the parts that do not depend on how the sound card
// is driven. Built on Windows (wasapi_player.cpp drives the card) and on Linux (linux_audio.cpp does).

#include "hl2/audio/wasapi_player.hpp"

#include "hl2/freedv/freedv_resampler.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace hl2::audio {

void WasapiPlayer::SetVolume(float volume) { _volume = std::clamp(volume, 0.0f, 1.0f); }

namespace {
// Shared by Enqueue/EnqueueInterleaved - `buffer`/`resamplePos` are always
// interpreted in FRAMES (groups of `sourceChannels` raw samples), so this
// is identical to the original mono-only logic when sourceChannels==1 (a
// frame and a sample are the same thing there).
void EnqueueFramesInto(
    std::deque<float>& buffer, double& resamplePos, int sourceChannels, size_t maxBufferedFrames,
    std::span<const float> interleavedSamples) {
    auto incomingFrames = interleavedSamples.size() / static_cast<size_t>(sourceChannels);
    size_t bufferedFrames = buffer.size() / static_cast<size_t>(sourceChannels);
    if (bufferedFrames + incomingFrames > maxBufferedFrames) {
        auto toDropFrames = (bufferedFrames + incomingFrames) - maxBufferedFrames;
        toDropFrames = std::min(toDropFrames, bufferedFrames);
        auto toDropSamples = toDropFrames * static_cast<size_t>(sourceChannels);
        buffer.erase(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(toDropSamples));
        resamplePos = std::max(0.0, resamplePos - static_cast<double>(toDropFrames));
    }
    buffer.insert(buffer.end(), interleavedSamples.begin(), interleavedSamples.end());
}
} // namespace

// Converts interleaved source-rate frames to device-rate frames into _resampled (a plain copy when the rates match). Caller holds _bufferMutex.
void WasapiPlayer::ConvertToDeviceRate(std::span<const float> interleaved) {
    if (_resamplers.empty()) {
        _resampled.assign(interleaved.begin(), interleaved.end());
        return;
    }
    const size_t channels = static_cast<size_t>(_sourceChannels);
    const size_t frames = interleaved.size() / channels;
    size_t outFrames = SIZE_MAX;
    for (size_t ch = 0; ch < channels; ++ch) {
        _resampleIn[ch].resize(frames);
        for (size_t i = 0; i < frames; ++i) _resampleIn[ch][i] = interleaved[i * channels + ch];
        _resampleOut[ch].clear();
        _resamplers[ch]->Process(_resampleIn[ch], _resampleOut[ch]);
        outFrames = std::min(outFrames, _resampleOut[ch].size());
    }
    _resampled.resize(outFrames * channels);
    for (size_t ch = 0; ch < channels; ++ch)
        for (size_t i = 0; i < outFrames; ++i) _resampled[i * channels + ch] = _resampleOut[ch][i];
}

void WasapiPlayer::Enqueue(std::span<const float> monoSamples) {
    _statEnqueuedFrames += monoSamples.size() / static_cast<size_t>(_sourceChannels);
    std::lock_guard lock(_bufferMutex);
    ConvertToDeviceRate(monoSamples);
    EnqueueFramesInto(_buffer, _resamplePos, _sourceChannels, MaxDeviceBufferedFrames(), _resampled);
}

void WasapiPlayer::EnqueueInterleaved(std::span<const float> interleavedSamples) {
    _statEnqueuedFrames += interleavedSamples.size() / static_cast<size_t>(_sourceChannels);
    std::lock_guard lock(_bufferMutex);
    ConvertToDeviceRate(interleavedSamples);
    EnqueueFramesInto(_buffer, _resamplePos, _sourceChannels, MaxDeviceBufferedFrames(), _resampled);
}

void WasapiPlayer::SetClockMatching(bool on) {
    std::lock_guard lock(_bufferMutex);
    _matcher = on && _sourceChannels == 1 && _deviceSampleRate > 0 ? std::make_unique<ClockMatcher>(_deviceSampleRate, 0.08) : nullptr;
}

void WasapiPlayer::SetCushion(double seconds) {
    std::lock_guard lock(_bufferMutex);
    _matcher = seconds > 0.0 && _deviceSampleRate > 0 ? std::make_unique<ClockMatcher>(_deviceSampleRate, seconds) : nullptr;
}

size_t WasapiPlayer::PullResampledInto(float* dest, size_t framesNeeded, int channels) {
    std::lock_guard lock(_bufferMutex);

    double step = 1.0;   // _buffer is already at the device rate (see ConvertToDeviceRate), so frames are read one for one
    float volume = _volume.load();
    size_t framesWritten = 0;
    size_t bufferedFrames = _buffer.size() / static_cast<size_t>(_sourceChannels);
    if (_matcher) {   // ...unless clock matching is on, which reads a hair faster or slower
        const ClockMatcher::Plan plan = _matcher->Next(bufferedFrames, framesNeeded);
        if (plan.hold) return 0;
        if (plan.drop > 0) {
            const size_t drop = std::min(plan.drop, bufferedFrames);
            _buffer.erase(_buffer.begin(), _buffer.begin() + static_cast<std::ptrdiff_t>(drop * static_cast<size_t>(_sourceChannels)));
            bufferedFrames -= drop;
            _resamplePos = 0.0;
        }
        step = plan.step;
    }

    for (; framesWritten < framesNeeded; framesWritten++) {
        size_t idx = static_cast<size_t>(_resamplePos);
        if (idx + 1 >= bufferedFrames) break; // underrun - not enough source data buffered yet

        double frac = _resamplePos - static_cast<double>(idx);
        float* outFrame = dest + framesWritten * static_cast<size_t>(channels);

        if (_sourceChannels == 1) {
            float sample = static_cast<float>(_buffer[idx] * (1.0 - frac) + _buffer[idx + 1] * frac) * volume;
            // Auto RX1/RX2 stereo split, 2026-09-11 - see SetChannelRoute's
            // own remarks (wasapi_player.hpp) for when/why this applies. A
            // device reporting fewer than 2 output channels can't be split
            // (no real L/R to route to), so route falls back to Both there
            // regardless of what MainWindow last set.
            ChannelRoute route = channels >= 2 ? _channelRoute.load() : ChannelRoute::Both;
            for (int ch = 0; ch < channels; ch++) {
                bool writeThisChannel = route == ChannelRoute::Both || (route == ChannelRoute::LeftOnly && ch == 0) ||
                                         (route == ChannelRoute::RightOnly && ch == 1);
                outFrame[ch] = writeThisChannel ? sample : 0.0f; // mono duplicated across every output channel (Both), or routed to just L/R (split)
            }
        } else {
            // Direct I/Q (or any future multi-channel source) - each
            // SOURCE channel is independently resampled and mapped to the
            // SAME-numbered device output channel (source ch0->device
            // ch0, ch1->ch1, ...), never duplicated. A device with fewer
            // output channels than the source just doesn't get the extra
            // ones (real device limitation, not a bug) - a device with
            // MORE gets silence on the unmapped extras, matching
            // RenderThreadMain's own silence-fill-then-overwrite pattern.
            for (int ch = 0; ch < channels; ch++) {
                if (ch >= _sourceChannels) { outFrame[ch] = 0.0f; continue; }
                size_t i0 = idx * static_cast<size_t>(_sourceChannels) + static_cast<size_t>(ch);
                size_t i1 = i0 + static_cast<size_t>(_sourceChannels);
                outFrame[ch] = static_cast<float>(_buffer[i0] * (1.0 - frac) + _buffer[i1] * frac) * volume;
            }
        }

        _resamplePos += step;
    }

    // Trim fully-consumed leading frames so the buffer doesn't grow
    // unbounded across many small Enqueue/Pull cycles.
    size_t consumedWholeFrames = static_cast<size_t>(_resamplePos);
    if (consumedWholeFrames > 0 && consumedWholeFrames <= bufferedFrames) {
        auto consumedSamples = consumedWholeFrames * static_cast<size_t>(_sourceChannels);
        _buffer.erase(_buffer.begin(), _buffer.begin() + static_cast<std::ptrdiff_t>(consumedSamples));
        _resamplePos -= static_cast<double>(consumedWholeFrames);
    }

    // Underrun tail is filled with silence by the caller (RenderThreadMain) -
    // this function just reports how many frames it genuinely had data for.
    return framesWritten;
}

}  // namespace hl2::audio
