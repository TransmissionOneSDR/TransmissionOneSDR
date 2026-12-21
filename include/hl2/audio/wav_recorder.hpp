#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <span>
#include <vector>

namespace hl2::audio {

/// Records mono 16-bit PCM to a WAV file that grows while recording (for long sessions, unlike ReplayBuffer which keeps a few minutes in memory).
///
/// Push() is called from the real-time receive thread and only converts and queues samples under a short lock. Flush() - called every half second
/// from the user interface thread - writes what has been queued. Stop() writes the rest and fixes the size fields in the header so the file plays.
class WavRecorder {
public:
    WavRecorder() = default;
    ~WavRecorder();
    WavRecorder(const WavRecorder&) = delete;
    WavRecorder& operator=(const WavRecorder&) = delete;

    /// Creates the file (replacing an existing one). False if it cannot be written.
    bool Start(const std::filesystem::path& path, int sampleRateHz, double maxSeconds = 3.0 * 3600.0);
    /// Writes the rest, fixes the header and closes. Safe to call when not recording.
    void Stop();

    [[nodiscard]] bool Recording() const { return _recording.load(std::memory_order_relaxed); }
    /// Real-time thread: queue samples. Ignored when not recording; recording ends itself (Recording() turns false) at maxSeconds.
    void Push(std::span<const float> samples);
    /// User interface thread: write the queued samples to disk.
    void Flush();
    /// Seconds of audio accepted so far (queued or written).
    [[nodiscard]] double Seconds() const;

private:
    void WriteHeader(std::uint32_t dataBytes);

    std::atomic<bool> _recording{false};
    std::mutex _mutex;                  // guards _pending and _acceptedSamples
    std::vector<std::int16_t> _pending;
    std::size_t _acceptedSamples = 0;
    std::size_t _maxSamples = 0;
    int _rate = 48000;
    std::ofstream _file;
    std::size_t _writtenSamples = 0;
};

} // namespace hl2::audio
