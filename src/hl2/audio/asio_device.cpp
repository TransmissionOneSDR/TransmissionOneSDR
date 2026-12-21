#include "hl2/audio/asio_device.hpp"
#include "hl2/freedv/freedv_resampler.hpp"

#include <algorithm>
#include <stdexcept>
#include <vector>

#include <pa_asio.h>
#include <portaudio.h>

namespace hl2::audio {

namespace {

// Pa_Initialize/Pa_Terminate calls nest safely per PortAudio's own docs
// (an internal refcount) - each AsioDuplexDevice (and ListAsioDrivers
// call) brackets its own use rather than requiring a single app-wide
// init call somewhere else, same "no shared global setup required"
// convention WasapiPlayer/WasapiCapture already have via CoInitializeEx.
class PaScope {
public:
    PaScope() : _err(Pa_Initialize()) {}
    ~PaScope() {
        if (_err == paNoError) Pa_Terminate();
    }
    PaScope(const PaScope&) = delete;
    PaScope& operator=(const PaScope&) = delete;
    [[nodiscard]] bool Ok() const noexcept { return _err == paNoError; }
    [[nodiscard]] PaError Error() const noexcept { return _err; }

private:
    PaError _err;
};

/// Resolves the ASIO host API index, or -1 if this PortAudio build has no
/// ASIO support compiled in (should not happen given vcpkg.json's
/// portaudio[asio] feature, but a real driver-less/misconfigured build is
/// a legitimate runtime condition to handle rather than assume away).
PaHostApiIndex FindAsioHostApi() { return Pa_HostApiTypeIdToHostApiIndex(paASIO); }

} // namespace

std::vector<AsioDriverInfo> ListAsioDrivers() {
    PaScope pa;
    if (!pa.Ok()) return {};

    PaHostApiIndex asioHost = FindAsioHostApi();
    if (asioHost < 0) return {};

    const PaHostApiInfo* hostInfo = Pa_GetHostApiInfo(asioHost);
    if (!hostInfo) return {};

    std::vector<AsioDriverInfo> result;
    for (int i = 0; i < hostInfo->deviceCount; i++) {
        PaDeviceIndex globalIndex = Pa_HostApiDeviceIndexToDeviceIndex(asioHost, i);
        if (globalIndex < 0) continue;
        const PaDeviceInfo* info = Pa_GetDeviceInfo(globalIndex);
        if (!info || !info->name) continue;
        result.push_back(AsioDriverInfo{info->name, info->name});
    }
    return result;
}

namespace {

/// Plain-function trampoline (not a capturing lambda - PaStreamCallback is
/// a C function pointer type, no closure state possible) bouncing into
/// the real per-instance logic via PortAudio's own userData parameter,
/// same pattern as any C-callback-API wrapper in this codebase.
int PaCallbackTrampoline(
    const void* input, void* output, unsigned long frameCount, const PaStreamCallbackTimeInfo*, PaStreamCallbackFlags,
    void* userData) {
    static_cast<AsioDuplexDevice*>(userData)->ProcessDuplex(static_cast<const float*>(input), static_cast<float*>(output), frameCount);
    return paContinue;
}

/// Resolves a driver name (AsioDriverInfo::id) to its PaDeviceIndex, or
/// the ASIO host API's first device if driverName is empty/not found -
/// matches WasapiPlayer/WasapiCapture's own "fall back rather than throw
/// on a stale saved id" spirit for the lookup itself, though (unlike
/// those two) AsioDuplexDevice's constructor still throws if NO ASIO
/// device exists at all - see this header's own remarks on why an ASIO
/// no-device case has no meaningful universal fallback the way a WASAPI
/// default endpoint does.
PaDeviceIndex ResolveAsioDevice(const std::string& driverName) {
    PaHostApiIndex asioHost = FindAsioHostApi();
    if (asioHost < 0) throw std::runtime_error("ASIO: PortAudio has no ASIO host API (not built with ASIO support?)");

    const PaHostApiInfo* hostInfo = Pa_GetHostApiInfo(asioHost);
    if (!hostInfo || hostInfo->deviceCount <= 0) throw std::runtime_error("ASIO: no ASIO drivers installed");

    if (!driverName.empty()) {
        for (int i = 0; i < hostInfo->deviceCount; i++) {
            PaDeviceIndex idx = Pa_HostApiDeviceIndexToDeviceIndex(asioHost, i);
            if (idx < 0) continue;
            const PaDeviceInfo* info = Pa_GetDeviceInfo(idx);
            if (info && info->name && driverName == info->name) return idx;
        }
        // Fall through to "first available" rather than throwing - same
        // stale-saved-selection tolerance WasapiPlayer/WasapiCapture have,
        // just without a true "system default" to land on, so this picks
        // whatever ASIO driver IS actually installed instead.
    }

    PaDeviceIndex idx = Pa_HostApiDeviceIndexToDeviceIndex(asioHost, 0);
    if (idx < 0) throw std::runtime_error("ASIO: no usable ASIO driver found");
    return idx;
}

} // namespace

AsioChannelCounts GetAsioChannelCounts(const std::string& driverName) {
    PaScope pa;
    if (!pa.Ok()) return {};
    try {
        const PaDeviceInfo* info = Pa_GetDeviceInfo(ResolveAsioDevice(driverName));
        if (!info) return {};
        return AsioChannelCounts{info->maxInputChannels, info->maxOutputChannels};
    } catch (const std::exception&) {
        return {};
    }
}

struct AsioDuplexDevice::Impl {
    PaScope pa;
    PaStream* stream = nullptr;
};

AsioDuplexDevice::AsioDuplexDevice(
    int sampleRate, size_t captureChunkSize, CaptureCallback captureCallback, const std::string& driverName, int inputChannel,
    int outputChannel, AsioMicSource micSource, int bufferFrames, int deviceSampleRate)
    : _sampleRate(sampleRate), _captureChunkSize(captureChunkSize), _captureCallback(std::move(captureCallback)), _micSource(micSource),
      _impl(new Impl()) {
    if (!_impl->pa.Ok()) {
        delete _impl;
        throw std::runtime_error(std::string("ASIO: Pa_Initialize failed - ") + Pa_GetErrorText(_impl->pa.Error()));
    }

    PaDeviceIndex deviceIndex;
    try {
        deviceIndex = ResolveAsioDevice(driverName);
    } catch (...) {
        delete _impl;
        throw;
    }

    const PaDeviceInfo* deviceInfo = Pa_GetDeviceInfo(deviceIndex);
    _driverName = (deviceInfo && deviceInfo->name) ? deviceInfo->name : "(unknown ASIO driver)";

    // Clamp against the real device's own channel count (a stale saved
    // channel selection from a previously-selected, now-different driver
    // is a real possibility - same defensive posture as
    // WasapiPlayer/WasapiCapture's own stale-device-id fallback).
    int maxIn = deviceInfo ? deviceInfo->maxInputChannels : 2;
    int maxOut = deviceInfo ? deviceInfo->maxOutputChannels : 2;
    if (inputChannel < 0 || inputChannel + 1 >= maxIn) inputChannel = 0;
    if (outputChannel < 0 || outputChannel + 1 >= maxOut) outputChannel = 0;

    // A stereo PAIR on both sides, selected via PortAudio's ASIO-specific
    // channelSelectors extension (pa_asio.h) - the portable
    // PaStreamParameters API alone can only ever address channels
    // starting from 0, which is why this needs the ASIO-specific
    // extension rather than just PaStreamParameters::channelCount (see
    // this class's own header remarks on inputChannel/outputChannel).
    // Input is a real pair (not just 1 channel) so AsioMicSource's own
    // Left/Right/Both choice in ProcessDuplex has real stereo data to
    // pick from - matches a known-good reference implementation's own
    // "IN pair" + "MIC source" combination exactly. These selector arrays
    // only need to stay alive
    // through Pa_OpenStream below (PortAudio reads them at open time,
    // not per-callback), so plain locals are fine.
    int inputSelectors[2] = {inputChannel, inputChannel + 1};
    PaAsioStreamInfo asioInputInfo{};
    asioInputInfo.size = sizeof(PaAsioStreamInfo);
    asioInputInfo.hostApiType = paASIO;
    asioInputInfo.version = 1;
    asioInputInfo.flags = paAsioUseChannelSelectors;
    asioInputInfo.channelSelectors = inputSelectors;

    int outputSelectors[2] = {outputChannel, outputChannel + 1};
    PaAsioStreamInfo asioOutputInfo{};
    asioOutputInfo.size = sizeof(PaAsioStreamInfo);
    asioOutputInfo.hostApiType = paASIO;
    asioOutputInfo.version = 1;
    asioOutputInfo.flags = paAsioUseChannelSelectors;
    asioOutputInfo.channelSelectors = outputSelectors;

    PaStreamParameters inputParams{};
    inputParams.device = deviceIndex;
    inputParams.channelCount = 2;
    inputParams.sampleFormat = paFloat32;
    inputParams.suggestedLatency = deviceInfo ? deviceInfo->defaultLowInputLatency : 0.0;
    inputParams.hostApiSpecificStreamInfo = &asioInputInfo;

    PaStreamParameters outputParams{};
    outputParams.device = deviceIndex;
    outputParams.channelCount = 2;
    outputParams.sampleFormat = paFloat32;
    outputParams.suggestedLatency = deviceInfo ? deviceInfo->defaultLowOutputLatency : 0.0;
    outputParams.hostApiSpecificStreamInfo = &asioOutputInfo;

    // Request WDSP's own rate (48000) directly first - real ASIO
    // interfaces generally support arbitrary/multiple rates, unlike
    // WASAPI shared mode's single fixed mix format (see WasapiPlayer's
    // own remarks on that constraint) - if it works, NO sample-rate
    // resampling is needed at all in ProcessDuplex, only buffer-size
    // rechunking. Falls back to the driver's own default rate (and
    // enables the resample path) if the driver rejects 48000 outright -
    // same defensive "never assume, always negotiate" posture
    // WasapiPlayer/WasapiCapture already take with their device's mix
    // format.
    // deviceSampleRate (Settings > ASIO sample rate) is asked for first; the app rate, then the driver default, are the fallbacks.
    double requestedRate = static_cast<double>(deviceSampleRate > 0 ? deviceSampleRate : sampleRate);
    // An explicit buffer size (see the header) is passed both as the frames-per-buffer and as the suggested latency; with the
    // default 0 the driver's own preferred size is used, as before.
    unsigned long framesPerBuffer = paFramesPerBufferUnspecified;
    if (bufferFrames >= 16) {
        framesPerBuffer = static_cast<unsigned long>(bufferFrames);
        inputParams.suggestedLatency = static_cast<double>(bufferFrames) / requestedRate;
        outputParams.suggestedLatency = static_cast<double>(bufferFrames) / requestedRate;
    }
    PaError err = Pa_OpenStream(
        &_impl->stream, &inputParams, &outputParams, requestedRate, framesPerBuffer, paNoFlag,
        PaCallbackTrampoline, this);

    if (err != paNoError && requestedRate != static_cast<double>(sampleRate)) {
        requestedRate = static_cast<double>(sampleRate);
        err = Pa_OpenStream(
            &_impl->stream, &inputParams, &outputParams, requestedRate, framesPerBuffer, paNoFlag,
            PaCallbackTrampoline, this);
    }

    if (err != paNoError && deviceInfo) {
        requestedRate = deviceInfo->defaultSampleRate;
        err = Pa_OpenStream(
            &_impl->stream, &inputParams, &outputParams, requestedRate, framesPerBuffer, paNoFlag,
            PaCallbackTrampoline, this);
    }

    if (err != paNoError) {
        std::string msg = std::string("ASIO: Pa_OpenStream failed for '") + _driverName + "' - " + Pa_GetErrorText(err);
        delete _impl;
        throw std::runtime_error(msg);
    }

    _nativeSampleRate = static_cast<int>(requestedRate);
    if (_nativeSampleRate != _sampleRate) {
        _captureResampler = std::make_unique<hl2::freedv::Resampler>(_nativeSampleRate, _sampleRate);
        _playbackResampler = std::make_unique<hl2::freedv::Resampler>(_sampleRate, _nativeSampleRate);
    }

    err = Pa_StartStream(_impl->stream);
    if (err != paNoError) {
        std::string msg = std::string("ASIO: Pa_StartStream failed for '") + _driverName + "' - " + Pa_GetErrorText(err);
        Pa_CloseStream(_impl->stream);
        delete _impl;
        throw std::runtime_error(msg);
    }
}

AsioDuplexDevice::~AsioDuplexDevice() {
    if (_impl->stream) {
        Pa_StopStream(_impl->stream);
        Pa_CloseStream(_impl->stream);
    }
    delete _impl;
}

void AsioDuplexDevice::SetVolume(float volume) { _volume = std::clamp(volume, 0.0f, 1.0f); }

void AsioDuplexDevice::Enqueue(std::span<const float> monoSamples) {
    std::lock_guard lock(_playbackMutex);

    // Same overflow policy as WasapiPlayer::Enqueue - discard OLDEST
    // buffered audio to make room rather than growing unbounded or
    // blocking the caller (a live monitor favors freshness).
    // Converted to the driver rate as it is queued, so the buffer holds driver-rate frames and the callback reads them one for one.
    std::span<const float> samples = monoSamples;
    if (_playbackResampler) {
        _playbackResampled.clear();
        _playbackResampler->Process(monoSamples, _playbackResampled);
        samples = _playbackResampled;
    }
    const size_t maxBuffered = _nativeSampleRate > 0 && _sampleRate > 0
        ? static_cast<size_t>(static_cast<double>(MaxBufferedFrames) * _nativeSampleRate / _sampleRate)
        : MaxBufferedFrames;
    auto incoming = samples.size();
    if (_playbackBuffer.size() + incoming > maxBuffered) {
        auto toDrop = (_playbackBuffer.size() + incoming) - maxBuffered;
        toDrop = std::min(toDrop, _playbackBuffer.size());
        _playbackBuffer.erase(_playbackBuffer.begin(), _playbackBuffer.begin() + static_cast<std::ptrdiff_t>(toDrop));
        _playbackResamplePos = std::max(0.0, _playbackResamplePos - static_cast<double>(toDrop));
    }

    _playbackBuffer.insert(_playbackBuffer.end(), samples.begin(), samples.end());
}

void AsioDuplexDevice::ProcessDuplex(const float* in, float* out, unsigned long frameCount) {
    _nativeBufferFrames = static_cast<int>(frameCount);

    // ---- Capture half (mirrors WasapiCapture::CaptureThreadMain's own
    // per-packet resample+chunk loop, run per-callback here instead of
    // per-WASAPI-packet - same technique, different cadence). `in` is a
    // real stereo PAIR, interleaved (see constructor's own
    // channelSelectors remarks) - downmixed to mono per _micSource
    // BEFORE resampling, matching a known-good reference implementation's
    // own "MIC source: Left/Right/Both" radio buttons.
    if (in && _captureCallback) {
        auto micSample = [&](unsigned long frame) -> float {
            const float* f = in + static_cast<size_t>(frame) * 2;
            switch (_micSource) {
                case AsioMicSource::Left: return f[0];
                case AsioMicSource::Right: return f[1];
                case AsioMicSource::Both: default: return (f[0] + f[1]) * 0.5f;
            }
        };

        // Mono at the driver rate, then converted to the app rate with the polyphase resampler (a plain copy when the rates match).
        _captureMono.resize(frameCount);
        for (unsigned long i = 0; i < frameCount; ++i) _captureMono[i] = micSample(i);
        if (_captureResampler) _captureResampler->Process(_captureMono, _capturePending);
        else _capturePending.insert(_capturePending.end(), _captureMono.begin(), _captureMono.end());

        while (_capturePending.size() >= _captureChunkSize) {
            _captureCallback(std::span<const float>(_capturePending.data(), _captureChunkSize));
            _capturePending.erase(_capturePending.begin(), _capturePending.begin() + static_cast<std::ptrdiff_t>(_captureChunkSize));
        }
    }

    // ---- Playback half (mirrors WasapiPlayer::PullResampledInto, same
    // linear-interpolation resample from _sampleRate (WDSP's rate) to
    // _nativeSampleRate (the ASIO driver's own negotiated rate) - just
    // writing straight into the ASIO output buffer instead of pulling on
    // demand from a separate render thread, since PortAudio's duplex
    // callback already IS that thread here. `out` is a real stereo PAIR
    // (see constructor's own channelSelectors remarks) - the same mono
    // sample is duplicated to both channels, matching WasapiPlayer's own
    // "duplicated across every output channel" convention.
    if (out) {
        std::lock_guard lock(_playbackMutex);
        const double step = 1.0;   // the buffer is already at the driver rate (see Enqueue)
        float volume = _volume.load();
        unsigned long framesWritten = 0;

        for (; framesWritten < frameCount; framesWritten++) {
            size_t idx = static_cast<size_t>(_playbackResamplePos);
            if (idx + 1 >= _playbackBuffer.size()) break; // underrun

            double frac = _playbackResamplePos - static_cast<double>(idx);
            float sample = static_cast<float>(_playbackBuffer[idx] * (1.0 - frac) + _playbackBuffer[idx + 1] * frac) * volume;
            out[framesWritten * 2] = sample;
            out[framesWritten * 2 + 1] = sample;
            _playbackResamplePos += step;
        }
        for (; framesWritten < frameCount; framesWritten++) {
            out[framesWritten * 2] = 0.0f; // underrun tail - silence
            out[framesWritten * 2 + 1] = 0.0f;
        }

        size_t consumedWhole = static_cast<size_t>(_playbackResamplePos);
        if (consumedWhole > 0 && consumedWhole <= _playbackBuffer.size()) {
            _playbackBuffer.erase(_playbackBuffer.begin(), _playbackBuffer.begin() + static_cast<std::ptrdiff_t>(consumedWhole));
            _playbackResamplePos -= static_cast<double>(consumedWhole);
        }
    }
}

} // namespace hl2::audio
