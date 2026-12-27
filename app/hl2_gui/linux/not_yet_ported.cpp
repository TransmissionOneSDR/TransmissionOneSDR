// Linux: the parts of the app that are built on Windows' own media, graphics and capture services are not ported yet.
// Each answers "not available", which the app already has to cope with. Delete an entry here as its Linux version is written.

#include "app_window_capture.hpp"
#include "audio_file_decoder.hpp"
#include "camera_capture.hpp"
#include "live_streamer.hpp"
#include "mp3_encoder.hpp"
#include "stream_encoders.hpp"
#include "video_background.hpp"

#include "hl2/audio/asio_device.hpp"
#include "hl2/freedv/freedv_resampler.hpp"

#include <stdexcept>

namespace hl2::gui {

namespace {
constexpr const char* kNotYet = "Not available on Linux yet.";
}

// Video backgrounds
bool VideoBackground::IsVideoFile(const QString&) { return false; }
std::shared_ptr<VideoBackground> VideoBackground::Acquire(const QString&) { return nullptr; }
bool VideoBackground::CanOpen(const QString&) { return false; }
VideoBackground::VideoBackground(QString path) : _path(std::move(path)) {}
VideoBackground::~VideoBackground() = default;
QImage VideoBackground::Frame() const { return {}; }

// Camera
std::vector<CameraDevice> CameraCapture::ListDevices() { return {}; }
CameraCapture::CameraCapture(QString symbolicLink) : _link(std::move(symbolicLink)) { _failed = true; }
CameraCapture::~CameraCapture() = default;
QImage CameraCapture::Frame() const { return {}; }

#ifndef T1_LINUX_AUDIO_FILES
// Audio files and MP3
bool DecodeAudioFileToMono48k(const QString&, std::vector<float>& out, QString& error, double, bool* truncated) {
    out.clear();
    if (truncated) *truncated = false;
    error = kNotYet;
    return false;
}
bool EncodeWavToMp3(const std::filesystem::path&, const std::filesystem::path&, int, std::string* error, const std::atomic<bool>*, int*) {
    if (error) *error = kNotYet;
    return false;
}
#endif

// Streaming
std::unique_ptr<H264Encoder> H264Encoder::Create(int, int, int, int, int, std::string* error, bool) {
    if (error) *error = kNotYet;
    return nullptr;
}
std::unique_ptr<AacEncoder> AacEncoder::Create(int, std::string* error) {
    if (error) *error = kNotYet;
    return nullptr;
}
LiveStreamer::~LiveStreamer() = default;
bool LiveStreamer::Start(const LiveStreamSettings&, std::string* error) {
    if (error) *error = kNotYet;
    return false;
}
void LiveStreamer::Stop() {}
LiveStatus LiveStreamer::Status() const { return {}; }
bool LiveStreamer::WantsPicture() const { return false; }
void LiveStreamer::PushPicture(const QImage&) {}
void LiveStreamer::PushAudio(LiveAudioSource, std::span<const float>) {}
AppWindowCapture::~AppWindowCapture() = default;
void AppWindowCapture::SetExcluded(const std::vector<const QWidget*>&) {}
void AppWindowCapture::SetExcludedHandles(std::vector<std::uintptr_t>) {}
QImage AppWindowCapture::Grab() { return {}; }

}  // namespace hl2::gui

// Sound cards are in src/hl2/audio/linux_audio.cpp. What is left here: ASIO (Windows only).
namespace hl2::audio {

std::vector<AsioDriverInfo> ListAsioDrivers() { return {}; }
AsioChannelCounts GetAsioChannelCounts(const std::string&) { return {}; }
AsioDuplexDevice::AsioDuplexDevice(int sampleRate, size_t captureChunkSize, CaptureCallback captureCallback, const std::string&, int, int,
                                   AsioMicSource micSource, int, int)
    : _sampleRate(sampleRate), _captureChunkSize(captureChunkSize), _captureCallback(std::move(captureCallback)), _micSource(micSource),
      _impl(nullptr) {
    throw std::runtime_error("ASIO is not available on Linux.");
}
AsioDuplexDevice::~AsioDuplexDevice() = default;
void AsioDuplexDevice::Enqueue(std::span<const float>) {}
void AsioDuplexDevice::SetVolume(float volume) { _volume = volume; }

}  // namespace hl2::audio
