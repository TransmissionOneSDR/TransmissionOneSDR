#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace hl2::audio {

/// Records raw receiver I/Q (stereo, I on the left channel, Q on the right) to a 16-bit PCM WAV that grows while recording, the format
/// SDR programs (HDSDR, SDR#, SDRuno...) open as an I/Q recording. At the radio's 192 kHz that is about 0.77 MB a second.
///
/// Push() is called from the real-time receive thread and only converts and queues samples under a short lock. Flush() - called every half
/// second from the user interface thread - writes what has been queued. Stop() writes the rest and fixes the size fields in the header.
class IqRecorder {
public:
    IqRecorder() = default;
    ~IqRecorder();
    IqRecorder(const IqRecorder&) = delete;
    IqRecorder& operator=(const IqRecorder&) = delete;

    /// Creates the file (replacing an existing one). The recording ends itself at `maxSeconds` (a WAV file cannot pass 4 GB).
    bool Start(const std::filesystem::path& path, int sampleRateHz, double maxSeconds = 70.0 * 60.0);
    /// Writes the rest, fixes the header and closes. Safe to call when not recording.
    void Stop();

    [[nodiscard]] bool Recording() const { return _recording.load(std::memory_order_relaxed); }
    /// Real-time thread: queue `frames` samples from interleaved I,Q floats. Ignored when not recording.
    void Push(const float* interleavedIq, std::size_t frames);
    /// User interface thread: write the queued samples to disk.
    void Flush();
    /// Seconds recorded so far (queued or written).
    [[nodiscard]] double Seconds() const;

private:
    void WriteHeader(std::uint32_t dataBytes);

    std::ofstream _file;
    std::atomic<bool> _recording{false};
    std::mutex _mutex;
    std::vector<std::int16_t> _pending; // interleaved I,Q
    std::size_t _acceptedFrames = 0;
    std::size_t _maxFrames = 0;
    std::size_t _writtenFrames = 0;
    int _rate = 192000;
};

/// Plays an I/Q WAV back: stereo, 16-bit or 24-bit PCM or 32-bit float. Read() is called from the receive thread, once per radio packet
/// batch, and returns the next samples; at the end it wraps round to the start so a short recording can run as a loop.
class IqPlayer {
public:
    /// Opens and checks the file. Returns an empty string on success, else the reason it cannot be played.
    [[nodiscard]] std::string Open(const std::filesystem::path& path);
    void Close();
    [[nodiscard]] bool IsOpen() const { return _open.load(std::memory_order_acquire); }

    /// Fills `interleavedIq` with `frames` I,Q float pairs; wraps at the end of the file. Returns false when no file is open.
    bool Read(float* interleavedIq, std::size_t frames);

    [[nodiscard]] int SampleRate() const { return _rate; }
    [[nodiscard]] double DurationSeconds() const { return _rate > 0 ? static_cast<double>(_totalFrames) / _rate : 0.0; }
    /// Where playback is now, in seconds.
    [[nodiscard]] double PositionSeconds() const { return _rate > 0 ? static_cast<double>(_positionFrames.load(std::memory_order_relaxed)) / _rate : 0.0; }

private:
    std::mutex _mutex; // Open/Close on the user interface thread against Read on the receive thread
    std::ifstream _file;
    std::atomic<bool> _open{false};
    std::atomic<std::size_t> _positionFrames{0};
    std::size_t _totalFrames = 0;
    std::streamoff _dataStart = 0;
    int _rate = 0;
    int _bytesPerSample = 2;
    bool _isFloat = false;
    std::vector<unsigned char> _raw;
};

} // namespace hl2::audio
