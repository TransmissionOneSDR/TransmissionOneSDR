// Linux sound input and output through PortAudio (PulseAudio or PipeWire where present, otherwise ALSA). It provides the same
// classes as the Windows WASAPI files, under the same names, so the rest of the program is unchanged.

#include "hl2/audio/audio_devices.hpp"
#include "hl2/audio/wasapi_capture.hpp"
#include "hl2/audio/wasapi_player.hpp"
#include "hl2/freedv/freedv_resampler.hpp"

#include <portaudio.h>

#include <algorithm>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace hl2::audio {
namespace {

std::mutex& LibraryMutex() {   // PortAudio's start-up, shut-down, open and close are not safe to run from two threads at once
    static std::mutex mutex;
    return mutex;
}

struct Library {
    Library() {
        std::lock_guard lock(LibraryMutex());
        if (const PaError error = Pa_Initialize(); error != paNoError)
            throw std::runtime_error(std::string("The sound system could not be started: ") + Pa_GetErrorText(error));
    }
    ~Library() {
        std::lock_guard lock(LibraryMutex());
        Pa_Terminate();
    }
};

// The sound server if there is one, so that other programs can use the card at the same time.
PaHostApiIndex PreferredHostApi() {
    for (PaHostApiIndex i = 0; i < Pa_GetHostApiCount(); ++i)
        if (std::string(Pa_GetHostApiInfo(i)->name) == "PulseAudio" && Pa_GetHostApiInfo(i)->deviceCount > 0) return i;
    return Pa_GetDefaultHostApi();
}

int Channels(const PaDeviceInfo& info, bool input) { return input ? info.maxInputChannels : info.maxOutputChannels; }

std::vector<AudioDeviceInfo> List(bool input) {
    const Library library;
    std::vector<AudioDeviceInfo> out;
    const PaHostApiIndex api = PreferredHostApi();
    for (PaDeviceIndex i = 0; i < Pa_GetDeviceCount(); ++i) {
        const PaDeviceInfo* info = Pa_GetDeviceInfo(i);
        if (info->hostApi == api && Channels(*info, input) > 0) out.push_back({info->name, info->name});   // the name is the id
    }
    return out;
}

// The saved device, or the system's default when none is saved or it has gone.
PaDeviceIndex Find(const std::string& id, bool input) {
    const PaHostApiIndex api = PreferredHostApi();
    if (!id.empty())
        for (PaDeviceIndex i = 0; i < Pa_GetDeviceCount(); ++i) {
            const PaDeviceInfo* info = Pa_GetDeviceInfo(i);
            if (info->hostApi == api && Channels(*info, input) > 0 && id == info->name) return i;
        }
    const PaHostApiInfo* host = api >= 0 ? Pa_GetHostApiInfo(api) : nullptr;
    const PaDeviceIndex fallback = !host ? paNoDevice : input ? host->defaultInputDevice : host->defaultOutputDevice;
    if (fallback == paNoDevice) throw std::runtime_error(input ? "No microphone or line input was found." : "No sound output was found.");
    return fallback;
}

struct Stream {
    PaStream* handle = nullptr;
    int rate = 48000;
    int channels = 2;
    std::string name;

    void Open(const std::string& id, bool input, int bufferMs) {
        const PaDeviceIndex device = Find(id, input);
        const PaDeviceInfo* info = Pa_GetDeviceInfo(device);
        PaStreamParameters p{};
        p.device = device;
        p.channelCount = channels = std::min(2, Channels(*info, input));
        p.sampleFormat = paFloat32;
        p.suggestedLatency = std::clamp(bufferMs, 20, 200) / 1000.0;
        if (Pa_IsFormatSupported(input ? &p : nullptr, input ? nullptr : &p, rate) != paFormatIsSupported)
            rate = static_cast<int>(info->defaultSampleRate);
        std::lock_guard lock(LibraryMutex());
        PaError error = Pa_OpenStream(&handle, input ? &p : nullptr, input ? nullptr : &p, rate, static_cast<unsigned long>(rate / 100),
                                      paClipOff, nullptr, nullptr);
        if (error == paNoError) error = Pa_StartStream(handle);
        if (error != paNoError) {
            if (handle) Pa_CloseStream(handle);
            handle = nullptr;
            throw std::runtime_error(std::string("Could not open \"") + info->name + "\": " + Pa_GetErrorText(error));
        }
        name = info->name;
    }
    ~Stream() {
        if (!handle) return;
        std::lock_guard lock(LibraryMutex());
        Pa_AbortStream(handle);
        Pa_CloseStream(handle);
    }
};

}  // namespace

std::vector<AudioDeviceInfo> ListOutputDevices() { return List(false); }
std::vector<AudioDeviceInfo> ListInputDevices() { return List(true); }

struct WasapiPlayer::Impl {
    Library library;   // first, so that it outlives the stream
    Stream stream;
};

WasapiPlayer::WasapiPlayer(int sourceSampleRate, const std::string& deviceId, bool, int sourceChannels, int bufferMs)
    : _sourceSampleRate(sourceSampleRate), _sourceChannels(sourceChannels), _impl(nullptr) {
    auto impl = std::make_unique<Impl>();
    impl->stream.Open(deviceId, false, bufferMs);
    _deviceSampleRate = impl->stream.rate;
    _deviceChannels = impl->stream.channels;
    _deviceName = impl->stream.name;
    if (_sourceSampleRate != _deviceSampleRate) {
        for (int ch = 0; ch < _sourceChannels; ++ch)
            _resamplers.push_back(std::make_unique<hl2::freedv::Resampler>(_sourceSampleRate, _deviceSampleRate));
        _resampleIn.resize(static_cast<size_t>(_sourceChannels));
        _resampleOut.resize(static_cast<size_t>(_sourceChannels));
    }
    _impl = impl.release();
    _renderThread = std::thread([this] { RenderThreadMain(); });
}

WasapiPlayer::~WasapiPlayer() {
    _stopping = true;
    if (_renderThread.joinable()) _renderThread.join();
    delete _impl;
}

void WasapiPlayer::RenderThreadMain() {
    const unsigned long frames = static_cast<unsigned long>(_deviceSampleRate / 100);   // 10 ms
    std::vector<float> block(frames * static_cast<size_t>(_deviceChannels));
    while (!_stopping.load()) {
        std::fill(block.begin(), block.end(), 0.0f);
        const size_t filled = PullResampledInto(block.data(), frames, _deviceChannels);
        _statPulledFrames += filled;
        if (filled < frames) ++_statUnderrunCalls;
        const PaError error = Pa_WriteStream(_impl->stream.handle, block.data(), frames);   // waits for room: this sets the pace
        if (error != paNoError && error != paOutputUnderflowed) Pa_Sleep(10);
    }
}

struct WasapiCapture::Impl {
    Library library;
    Stream stream;
};

WasapiCapture::WasapiCapture(int targetSampleRate, size_t chunkSize, Callback callback, const std::string& deviceId, bool, int bufferMs)
    : _targetSampleRate(targetSampleRate), _chunkSize(chunkSize), _callback(std::move(callback)), _impl(nullptr) {
    auto impl = std::make_unique<Impl>();
    impl->stream.Open(deviceId, true, bufferMs);
    _deviceSampleRate = impl->stream.rate;
    _deviceChannels = impl->stream.channels;
    _deviceName = impl->stream.name;
    _impl = impl.release();
    _captureThread = std::thread([this] { CaptureThreadMain(); });
}

WasapiCapture::~WasapiCapture() {
    _stopping = true;
    if (_captureThread.joinable()) _captureThread.join();
    delete _impl;
}

void WasapiCapture::CaptureThreadMain() {
    const unsigned long frames = static_cast<unsigned long>(_deviceSampleRate / 100);   // 10 ms
    const size_t channels = static_cast<size_t>(_deviceChannels);
    std::vector<float> block(frames * channels);
    std::vector<float> mono(frames);
    std::unique_ptr<hl2::freedv::Resampler> resampler;
    if (_deviceSampleRate != _targetSampleRate) resampler = std::make_unique<hl2::freedv::Resampler>(_deviceSampleRate, _targetSampleRate);
    while (!_stopping.load()) {
        const PaError error = Pa_ReadStream(_impl->stream.handle, block.data(), frames);
        if (error != paNoError && error != paInputOverflowed) {
            Pa_Sleep(10);
            continue;
        }
        for (size_t i = 0; i < frames; ++i) {
            float sum = 0.0f;
            for (size_t ch = 0; ch < channels; ++ch) sum += block[i * channels + ch];
            mono[i] = sum / static_cast<float>(channels);
        }
        if (resampler) resampler->Process(mono, _pending);
        else _pending.insert(_pending.end(), mono.begin(), mono.end());
        while (_pending.size() >= _chunkSize) {
            if (_callback) _callback(std::span<const float>(_pending.data(), _chunkSize));
            _pending.erase(_pending.begin(), _pending.begin() + static_cast<std::ptrdiff_t>(_chunkSize));
        }
    }
}

}  // namespace hl2::audio
