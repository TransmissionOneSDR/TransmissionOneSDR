#pragma once

// Anti-VOX (2026-11-29): the receiver's sound coming out of the speaker must not key the transmitter through VOX. The same
// principle WDSP's VOX uses (guide 12.3), added to this program's own VOX: while the speaker is sounding, the microphone
// has to be that much louder to count as a voice. It only ever makes VOX harder to key. It is not used once VOX has keyed
// (the receiver is silent then), so it can neither key the transmitter nor drop it.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <span>

namespace hl2::gui {

/// How loud the speaker has been lately: the RMS of what was last sent to it, held and let fall so that the sound still on
/// its way through the speaker, the room and the microphone is covered. Written by an audio thread, read by the GUI.
class SpeakerLevel {
public:
    static constexpr double kReleaseMs = 250.0;   // falls to about a third in this time
    static constexpr std::int64_t kGoneMs = 800;  // nothing sent for this long: silence

    void Push(std::span<const float> samples, float volume, std::int64_t nowMs) {
        if (samples.empty()) return;
        double sum = 0.0;
        for (const float s : samples) sum += static_cast<double>(s) * s;
        const float now = static_cast<float>(std::sqrt(sum / static_cast<double>(samples.size()))) * std::max(0.0f, volume);
        _level.store(std::max(now, At(nowMs)), std::memory_order_relaxed);
        _atMs.store(nowMs, std::memory_order_relaxed);
    }

    [[nodiscard]] float At(std::int64_t nowMs) const {
        const std::int64_t age = std::max<std::int64_t>(0, nowMs - _atMs.load(std::memory_order_relaxed));
        if (age > kGoneMs) return 0.0f;
        return _level.load(std::memory_order_relaxed) * static_cast<float>(std::exp(-static_cast<double>(age) / kReleaseMs));
    }

private:
    std::atomic<float> _level{0.0f};
    std::atomic<std::int64_t> _atMs{-1'000'000};
};

/// Whether the microphone counts as a voice: louder than the VOX threshold plus the anti-VOX figure times the speaker's
/// level. A figure of 0 leaves VOX as it was without anti-VOX.
[[nodiscard]] inline bool VoxHearsVoice(float micRms, float threshold, float speakerRms, float antiVox) {
    return micRms > threshold + std::max(0.0f, antiVox) * std::max(0.0f, speakerRms);
}

} // namespace hl2::gui
