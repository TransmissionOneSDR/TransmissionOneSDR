#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

namespace hl2::audio {

/// The last few minutes of receive audio, kept in memory (never written anywhere unless the operator saves a clip) so a missed
/// callsign can be played again ("Instant Replay"). Stored as 16-bit samples: three minutes at 48 kHz is about 17 MB.
///
/// Push() is called from the real-time receive thread and only copies and converts a block under a short lock; Snapshot() is
/// called from the user interface thread.
class ReplayBuffer {
public:
    ReplayBuffer(int sampleRateHz, int capacitySeconds);

    /// While disabled, Push() does nothing and the memory is released.
    void SetEnabled(bool enabled);
    [[nodiscard]] bool Enabled() const { return _enabled.load(std::memory_order_relaxed); }

    void Push(std::span<const float> samples);

    /// The most recent `seconds` of audio (fewer if less is stored), oldest first, as floats in -1..1.
    [[nodiscard]] std::vector<float> Snapshot(double seconds) const;

    [[nodiscard]] double BufferedSeconds() const;
    [[nodiscard]] int SampleRateHz() const { return _rate; }
    [[nodiscard]] int CapacitySeconds() const { return _capacitySeconds; }
    void Clear();

private:
    int _rate;
    int _capacitySeconds;
    std::atomic<bool> _enabled{false};
    mutable std::mutex _mutex;
    std::vector<std::int16_t> _ring;   // allocated on demand
    std::size_t _writePos = 0;         // next slot to write
    std::size_t _stored = 0;           // valid samples (<= ring size)
};

/// Writes mono 16-bit PCM WAV. Returns false if the file could not be written.
[[nodiscard]] bool WriteWav16(const std::filesystem::path& path, std::span<const float> samples, int sampleRateHz);

/// Samples (-1..1) + the rate they were recorded at - the pair ReadWav16 returns.
struct WavAudio {
    std::vector<float> samples;
    int sampleRateHz = 0;
};

/// Reads a mono 16-bit PCM WAV file (the one format WriteWav16 above ever
/// produces - this app's Voice Keyer feature, 2026-10-02, is the first
/// caller that needs to read one of its own earlier WriteWav16 outputs
/// back). Scans chunks rather than assuming WriteWav16's own fixed
/// layout, so it tolerates extra chunks a different tool might have
/// added, but returns std::nullopt for anything that isn't PCM/mono/16-bit
/// (no resampling or channel-mixing here - out of scope for what this app
/// itself ever writes).
[[nodiscard]] std::optional<WavAudio> ReadWav16(const std::filesystem::path& path);

} // namespace hl2::audio
