#include "hl2/audio/wasapi_capture.hpp"
#include "hl2/audio/pro_audio_thread.hpp"
#include "hl2/freedv/freedv_resampler.hpp"

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <memory>
#include <stdexcept>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX // windows.h's own min/max macros would otherwise mangle every std::min/std::max call below
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>

namespace hl2::audio {

namespace {

// Same minimal move-only COM RAII wrapper as wasapi_player.cpp - kept as
// a local duplicate (not a shared header) for the same reason that file
// gives: avoids pulling in WRL/ATL for just a handful of interfaces, and
// this project doesn't yet have a shared "windows COM helpers" header
// worth introducing for two call sites.
template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { Reset(); }

    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    ComPtr(ComPtr&& other) noexcept : _ptr(other._ptr) { other._ptr = nullptr; }
    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != &other) {
            Reset();
            _ptr = other._ptr;
            other._ptr = nullptr;
        }
        return *this;
    }

    T** ReleaseAndGetAddressOf() {
        Reset();
        return &_ptr;
    }

    T* Get() const noexcept { return _ptr; }
    T* operator->() const noexcept { return _ptr; }
    explicit operator bool() const noexcept { return _ptr != nullptr; }

    void Reset() {
        if (_ptr) {
            _ptr->Release();
            _ptr = nullptr;
        }
    }

private:
    T* _ptr = nullptr;
};

void ThrowIfFailed(HRESULT hr, const char* what) {
    if (FAILED(hr)) {
        // Real bug fix, 2026-08-21 - see WasapiPlayer::ThrowIfFailed's own
        // identical remarks (wasapi_player.cpp) for the full story: this
        // was formatting DECIMAL despite the "0x" prefix, hiding real
        // HRESULTs behind garbled digits in every error dialog.
        char hexBuf[16];
        std::snprintf(hexBuf, sizeof(hexBuf), "%08X", static_cast<unsigned>(hr));
        throw std::runtime_error(std::string("WASAPI capture: ") + what + " failed, hr=0x" + hexBuf);
    }
}

std::string WideToUtf8(const wchar_t* wide) {
    if (!wide) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string result(static_cast<size_t>(len) - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, result.data(), len, nullptr, nullptr);
    return result;
}

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (len <= 0) return {};
    std::wstring result(static_cast<size_t>(len) - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, result.data(), len);
    return result;
}

} // namespace

struct WasapiCapture::Impl {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> audioClient;
    ComPtr<IAudioCaptureClient> captureClient;
    WAVEFORMATEX* mixFormat = nullptr; // freed via CoTaskMemFree in the destructor
    HANDLE captureEvent = nullptr;
};

namespace {

/// One-time COM negotiation, mirrors wasapi_player.cpp's own
/// NegotiateDevice - eCapture/eCommunications instead of eRender/
/// eMultimedia (the "communications" endpoint is what Windows itself treats
/// as the active mic for VoIP-style apps, distinct from the plain
/// default "multimedia" capture device).
void NegotiateDevice(
    WasapiCapture::Impl& impl, const std::string& deviceId, std::string& outDeviceName, int& outDeviceSampleRate,
    int& outDeviceChannels, bool exclusive, int bufferMs) {
    // Real bug fix 2026-09-07 - see WasapiPlayer::NegotiateDevice's own
    // identical remarks (wasapi_player.cpp) for the full story: calling
    // CoUninitialize() here (removed) could tear down the whole process's
    // COM multi-threaded apartment out from under the audioClient/
    // captureClient this function just created, moments before
    // CaptureThreadMain spawns and starts using them - a real, plausible
    // root cause for a project note's
    // never-root-caused STATUS_HEAP_CORRUPTION.
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) ThrowIfFailed(hr, "CoInitializeEx (negotiation)");

    ThrowIfFailed(
        CoCreateInstance(
            __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
            reinterpret_cast<void**>(impl.enumerator.ReleaseAndGetAddressOf())),
        "CoCreateInstance(MMDeviceEnumerator)");

    // See WasapiPlayer's own NegotiateDevice remarks - identical
    // specific-device-with-fallback logic here.
    HRESULT specificDeviceHr = E_FAIL;
    if (!deviceId.empty()) {
        specificDeviceHr = impl.enumerator->GetDevice(Utf8ToWide(deviceId).c_str(), impl.device.ReleaseAndGetAddressOf());
    }

    if (deviceId.empty() || FAILED(specificDeviceHr)) {
        ThrowIfFailed(
            impl.enumerator->GetDefaultAudioEndpoint(eCapture, eCommunications, impl.device.ReleaseAndGetAddressOf()),
            "GetDefaultAudioEndpoint");
    }

    ComPtr<IPropertyStore> props;
    if (SUCCEEDED(impl.device->OpenPropertyStore(STGM_READ, props.ReleaseAndGetAddressOf()))) {
        PROPVARIANT nameVar;
        PropVariantInit(&nameVar);
        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &nameVar))) {
            outDeviceName = WideToUtf8(nameVar.pwszVal);
        }
        PropVariantClear(&nameVar);
    }

    // Real bug fix, 2026-08-21 - see WasapiPlayer::NegotiateDevice's own
    // identical remarks (wasapi_player.cpp) for the full story: a device
    // that resolves via GetDevice() above can still fail Activate() if it
    // was disconnected/reconfigured since being saved
    // (AUDCLNT_E_DEVICE_INVALIDATED). Retry once against the default
    // capture endpoint before giving up, same fallback philosophy as the
    // stale-ID case just above.
    HRESULT activateHr = impl.device->Activate(
        __uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(impl.audioClient.ReleaseAndGetAddressOf()));
    if (FAILED(activateHr) && !deviceId.empty() && SUCCEEDED(specificDeviceHr)) {
        std::cerr << "[WasapiCapture] Activate failed on requested device (hr=0x" << std::hex
                   << static_cast<unsigned>(activateHr) << std::dec << "), falling back to default endpoint\n";
        ThrowIfFailed(
            impl.enumerator->GetDefaultAudioEndpoint(eCapture, eCommunications, impl.device.ReleaseAndGetAddressOf()),
            "GetDefaultAudioEndpoint [Activate fallback retry]");
        outDeviceName.clear();
        if (SUCCEEDED(impl.device->OpenPropertyStore(STGM_READ, props.ReleaseAndGetAddressOf()))) {
            PROPVARIANT nameVar;
            PropVariantInit(&nameVar);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &nameVar))) {
                outDeviceName = WideToUtf8(nameVar.pwszVal);
            }
            PropVariantClear(&nameVar);
        }
        activateHr = impl.device->Activate(
            __uuidof(IAudioClient), CLSCTX_ALL, nullptr,
            reinterpret_cast<void**>(impl.audioClient.ReleaseAndGetAddressOf()));
    }
    ThrowIfFailed(activateHr, "IMMDevice::Activate(IAudioClient)");

    ThrowIfFailed(impl.audioClient->GetMixFormat(&impl.mixFormat), "GetMixFormat");
    outDeviceSampleRate = static_cast<int>(impl.mixFormat->nSamplesPerSec);
    outDeviceChannels = impl.mixFormat->nChannels;

    // 100ms buffer, event-driven - see this header's own remarks on the
    // deliberate choice of event-sync over polling. WASAPI shared mode
    // only reliably accepts the device's own mix format (passed through
    // unmodified here, same as WasapiPlayer's own render side).
    // bufferMs is now caller-configurable, 2026-08-23 - see WasapiPlayer's
    // own identical NegotiateDevice remarks (real reference-implementation
    // VAC Buffer Size equivalent). Default 100 unchanged.
    const REFERENCE_TIME BufferDuration100ns = static_cast<REFERENCE_TIME>(bufferMs) * 10000; // ms -> 100ns units
    // Exclusive mode, 2026-08-17 - see WasapiPlayer::NegotiateDevice's own
    // identical remarks (real WASAPI exclusive-mode caveats: device
    // period alignment, mix-format-not-guaranteed-exclusive-compatible -
    // both real, expected failure modes, hence the graceful shared-mode
    // fallback rather than a hard throw).
    bool openedExclusive = false;
    if (exclusive) {
        REFERENCE_TIME defaultPeriod = 0, minPeriod = 0;
        HRESULT periodHr = impl.audioClient->GetDevicePeriod(&defaultPeriod, &minPeriod);
        HRESULT exclusiveHr = SUCCEEDED(periodHr)
            ? impl.audioClient->Initialize(
                  AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, defaultPeriod, defaultPeriod,
                  impl.mixFormat, nullptr)
            : periodHr;
        if (SUCCEEDED(exclusiveHr)) {
            openedExclusive = true;
        } else {
            std::cerr << "[WasapiCapture] Exclusive mode failed (hr=0x" << std::hex
                       << static_cast<unsigned>(exclusiveHr) << std::dec << "), falling back to shared mode\n";
            ThrowIfFailed(
                impl.device->Activate(
                    __uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                    reinterpret_cast<void**>(impl.audioClient.ReleaseAndGetAddressOf())),
                "IMMDevice::Activate(IAudioClient) [exclusive fallback retry]");
            CoTaskMemFree(impl.mixFormat);
            impl.mixFormat = nullptr;
            ThrowIfFailed(impl.audioClient->GetMixFormat(&impl.mixFormat), "GetMixFormat [exclusive fallback retry]");
            outDeviceSampleRate = static_cast<int>(impl.mixFormat->nSamplesPerSec);
            outDeviceChannels = impl.mixFormat->nChannels;
        }
    }
    if (!openedExclusive) {
        ThrowIfFailed(
            impl.audioClient->Initialize(
                AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, BufferDuration100ns, 0, impl.mixFormat,
                nullptr),
            "IAudioClient::Initialize");
    }

    impl.captureEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!impl.captureEvent) throw std::runtime_error("WASAPI capture: CreateEventW failed");
    ThrowIfFailed(impl.audioClient->SetEventHandle(impl.captureEvent), "SetEventHandle");

    ThrowIfFailed(
        impl.audioClient->GetService(
            __uuidof(IAudioCaptureClient), reinterpret_cast<void**>(impl.captureClient.ReleaseAndGetAddressOf())),
        "GetService(IAudioCaptureClient)");

    // No CoUninitialize() here - see this function's own remarks up top.
}

} // namespace

WasapiCapture::WasapiCapture(
    int targetSampleRate, size_t chunkSize, Callback callback, const std::string& deviceId, bool exclusive, int bufferMs)
    : _targetSampleRate(targetSampleRate), _chunkSize(chunkSize), _callback(std::move(callback)), _impl(new Impl()) {
    // Same exception-safety fix as WasapiPlayer's own constructor (audit
    // finding 2026-08-29) - see its remarks for the full reasoning. This
    // is the mic-capture path that ultimately feeds TxChannel::Process,
    // so a leak-driven failure to (re)open the capture device is a real
    // path to losing mic audio for TX.
    try {
        NegotiateDevice(*_impl, deviceId, _deviceName, _deviceSampleRate, _deviceChannels, exclusive, bufferMs);
    } catch (...) {
        if (_impl->mixFormat) CoTaskMemFree(_impl->mixFormat);
        if (_impl->captureEvent) CloseHandle(_impl->captureEvent);
        delete _impl;
        throw;
    }
    _captureThread = std::thread([this] { CaptureThreadMain(); });
}

WasapiCapture::~WasapiCapture() {
    _stopping = true;
    if (_captureThread.joinable()) _captureThread.join();

    if (_impl->mixFormat) CoTaskMemFree(_impl->mixFormat);
    if (_impl->captureEvent) CloseHandle(_impl->captureEvent);
    delete _impl;
}

void WasapiCapture::CaptureThreadMain() {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool comInitializedHere = SUCCEEDED(hr);
    const ProAudioThread proAudio;   // the multimedia scheduler looks after this thread (finding 4, 2026-12-14)

    hr = _impl->audioClient->Start();
    if (FAILED(hr)) {
        std::cerr << "[WasapiCapture] IAudioClient::Start failed, hr=0x" << std::hex << static_cast<unsigned>(hr) << "\n";
        if (comInitializedHere) CoUninitialize();
        return;
    }

    // Device-rate mono scratch, refilled from each packet, then fed
    // through the resampler below - separate from _pending (which holds
    // already-resampled, target-rate samples awaiting chunking).
    std::vector<float> deviceRateMono;
    std::unique_ptr<hl2::freedv::Resampler> resampler;
    if (_deviceSampleRate != _targetSampleRate) resampler = std::make_unique<hl2::freedv::Resampler>(_deviceSampleRate, _targetSampleRate);

    while (!_stopping.load()) {
        DWORD waitResult = WaitForSingleObject(_impl->captureEvent, 200);
        if (_stopping.load()) break;
        if (waitResult != WAIT_OBJECT_0) continue; // timeout - loop back and check _stopping again

        UINT32 packetLength = 0;
        if (FAILED(_impl->captureClient->GetNextPacketSize(&packetLength))) continue;

        while (packetLength != 0) {
            BYTE* data = nullptr;
            UINT32 framesAvailable = 0;
            DWORD flags = 0;
            if (FAILED(_impl->captureClient->GetBuffer(&data, &framesAvailable, &flags, nullptr, nullptr))) break;

            deviceRateMono.resize(framesAvailable);
            bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            auto* samples = reinterpret_cast<const float*>(data);
            for (UINT32 i = 0; i < framesAvailable; i++) {
                if (silent) {
                    deviceRateMono[i] = 0.0f;
                    continue;
                }
                // Downmix to mono by averaging every channel in the
                // frame, done inline here rather than via a separate
                // sample-provider chain.
                float sum = 0.0f;
                for (int ch = 0; ch < _deviceChannels; ch++)
                    sum += samples[static_cast<size_t>(i) * static_cast<size_t>(_deviceChannels) + static_cast<size_t>(ch)];
                deviceRateMono[i] = sum / static_cast<float>(_deviceChannels);
            }

            _impl->captureClient->ReleaseBuffer(framesAvailable);

            // Device rate -> target rate. Equal rates pass straight through untouched. Otherwise WDSP's polyphase FIR resampler
            // (the one FreeDV uses: low-pass at 0.45 x the lower rate, so no aliasing and no dulling below the new Nyquist) does
            // the conversion; it replaced a straight-line interpolation that folded high frequencies back into the audio.
            if (resampler) {
                resampler->Process(deviceRateMono, _pending);
            } else {
                _pending.insert(_pending.end(), deviceRateMono.begin(), deviceRateMono.end());
            }

            while (_pending.size() >= _chunkSize) {
                if (_callback) _callback(std::span<const float>(_pending.data(), _chunkSize));
                _pending.erase(_pending.begin(), _pending.begin() + static_cast<std::ptrdiff_t>(_chunkSize));
            }

            if (FAILED(_impl->captureClient->GetNextPacketSize(&packetLength))) break;
        }
    }

    _impl->audioClient->Stop();
    if (comInitializedHere) CoUninitialize();
}

} // namespace hl2::audio
