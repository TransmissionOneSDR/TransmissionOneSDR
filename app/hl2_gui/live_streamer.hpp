#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <deque>
#include <filesystem>
#include <mutex>
#include <span>
#include <string>
#include <thread>

#include <QImage>

// The live stream engine behind Go Live: takes the application pictures and the audio, encodes them (H.264 video, AAC audio, both from
// Windows' own encoders) and sends them to an RTMP / RTMPS server such as YouTube Live, or writes them to an FLV file for a test.
// Start() returns at once; connecting and sending happen on a worker thread. Pictures and audio can be pushed from any thread.
namespace hl2::gui {

struct LiveStreamSettings {
    int width = 1280;           // the stream's picture size (even numbers); the application picture is fitted into it with black bars
    int height = 720;
    int fps = 30;
    int videoKbps = 4500;
    int audioKbps = 128;
    bool hardwareEncoder = true;   // use the graphics card's H.264 encoder when there is one
    std::string url;            // rtmp://host[:port]/app or rtmps://host[:port]/app ; ignored when `filePath` is set
    std::string streamKey;
    std::filesystem::path filePath;   // when not empty: write an FLV test file instead of connecting
};

enum class LiveState { Idle, Connecting, Live, Failed, Stopped };

struct LiveStatus {
    LiveState state = LiveState::Idle;
    std::string message;                 // the reason when Failed, otherwise a short description
    double seconds = 0;                  // how long it has been live
    std::uint64_t videoFrames = 0;
    std::uint64_t droppedFrames = 0;     // pictures that arrived while the encoder was still busy
    double kbps = 0;                     // measured over the last few seconds
    double workerMs = 0;                 // average time the worker needs for one picture (scaling, conversion, encoding, sending)
    std::string encoderName;             // which encoder is doing the work
    std::uint64_t encoderDropped = 0;    // pictures the encoder was too busy to take
    std::uint64_t queueDropped = 0;      // pictures replaced by a newer one before the worker could take them
    double captureMs = 0;                // average time the capture thread needs for one picture (only when a picture source is set)
};

enum class LiveAudioSource { Rx1 = 0, Rx2 = 1, Mic = 2 };

class LiveStreamer {
public:
    LiveStreamer() = default;
    ~LiveStreamer();
    LiveStreamer(const LiveStreamer&) = delete;
    LiveStreamer& operator=(const LiveStreamer&) = delete;

    /// Starts connecting and streaming. False (with `error`) only for bad settings or when a stream is already running.
    [[nodiscard]] bool Start(const LiveStreamSettings& settings, std::string* error);
    /// Stops and waits for the worker. Safe to call at any time.
    void Stop();
    [[nodiscard]] bool IsRunning() const { return _running.load(); }
    [[nodiscard]] LiveStatus Status() const;
    /// Whether the picture queue wants another picture (false while the encoder is still busy with the last ones).
    [[nodiscard]] bool WantsPicture() const;

    /// The application picture. Cheap to call; copies nothing but the QImage handle.
    void PushPicture(const QImage& image);
    /// Instead of being pushed, pictures can be pulled: when a source is set (before Start) the worker thread itself takes a picture from it at the stream
    /// rate. The source runs on the worker thread, so a cheap capture then costs the program's display nothing.
    void SetPictureSource(std::function<QImage()> source) {
        std::lock_guard lock(_sourceMutex);   // the capture thread may be calling the old source right now
        _pictureSource = std::move(source);
    }
    /// Receiver / microphone audio, mono floats at 48 kHz. Any thread, any chunk size.
    void PushAudio(LiveAudioSource source, std::span<const float> samples);
    /// When false the audio sources are ignored (a stream of silence goes out). Defaults to true.
    void SetSourceEnabled(LiveAudioSource source, bool enabled) { _sourceEnabled[static_cast<size_t>(source)].store(enabled); }

private:
    void Run(LiveStreamSettings settings);        // COM around RunStream
    void RunStream(LiveStreamSettings settings);  // everything holding COM objects lives and dies in here
    /// When a picture source is set: takes pictures from it at the stream rate on its own thread, so capturing overlaps the worker's encoding.
    void CaptureLoop(int fps);
    void SetState(LiveState state, const std::string& message);
    /// 1024 mixed samples (one AAC frame's worth), silence where a source has nothing.
    void PullMixedFrame(std::vector<float>& out, size_t frames);

    std::thread _thread;
    std::thread _captureThread;
    std::atomic<bool> _running{false};
    std::atomic<bool> _stopRequested{false};

    mutable std::mutex _statusMutex;
    LiveStatus _status;

    mutable std::mutex _pictureMutex;
    std::condition_variable _pictureReady;
    std::deque<QImage> _pictures;
    std::atomic<std::uint64_t> _dropped{0};
    std::atomic<double> _captureMs{0.0};
    std::mutex _sourceMutex;
    std::function<QImage()> _pictureSource;   // guarded by _sourceMutex

    std::mutex _audioMutex;
    std::deque<float> _audio[3];
    double _drift[3] = {0.0, 0.0, 0.0};   // fractional read position of each queue, guarded by _audioMutex
    std::atomic<bool> _sourceEnabled[3] = {true, true, true};
};

} // namespace hl2::gui
