#include "hl2/audio/wasapi_player.hpp"
#include "hl2/audio/pro_audio_thread.hpp"
#include "hl2/freedv/freedv_resampler.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX // windows.h's own min/max macros would otherwise mangle every std::min/std::max call below
#include <windows.h>
#include <tlhelp32.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>

namespace hl2::audio {

namespace {

// Minimal move-only RAII wrapper for a COM interface pointer - avoids
// pulling in WRL/ATL for just this file's handful of interfaces. Supports
// move so it can be built up locally and then transferred into _impl's
// members without any manual AddRef/Release bookkeeping.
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

    /// For passing to a COM factory function expecting `T**` - releases
    /// any current pointer first, matching the usual "out parameter"
    /// convention those functions expect (an already-populated pointer
    /// would leak).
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
        // Real bug fix, 2026-08-21 (user-reported garbled "hr=0x2290679812"
        // in a real Connect-failed error dialog) - std::to_string on an
        // unsigned int formats DECIMAL, not hex, despite the "0x" prefix
        // right next to it claiming otherwise - every HRESULT this ever
        // printed was the plain decimal value of the error code with a
        // misleading hex-looking prefix slapped on, not actually hex at
        // all. Confirmed real-world impact: that exact garbled value
        // decodes (as decimal) to the genuine, well-known
        // AUDCLNT_E_DEVICE_INVALIDATED (0x88890004) once actually
        // formatted correctly - a real, diagnosable WASAPI error this bug
        // had been hiding behind nonsense digits.
        char hexBuf[16];
        std::snprintf(hexBuf, sizeof(hexBuf), "%08X", static_cast<unsigned>(hr));
        throw std::runtime_error(std::string("WASAPI: ") + what + " failed, hr=0x" + hexBuf);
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

struct WasapiPlayer::Impl {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> audioClient;
    ComPtr<IAudioRenderClient> renderClient;
    WAVEFORMATEX* mixFormat = nullptr; // freed via CoTaskMemFree in the destructor
    HANDLE renderEvent = nullptr;
    uint32_t bufferFrameCount = 0;
};

namespace {

/// All the one-time COM negotiation (device enumeration, mix format,
/// device name, event-driven shared-mode client setup) - runs on whichever
/// thread constructs WasapiPlayer, with its own transient COM
/// initialization (the render thread does its own separate
/// CoInitializeEx later, since COM apartments are per-thread and this
/// object's audioClient/renderClient are then used exclusively from
/// there for the rest of its life).
// Per-launch diagnostic, 2026-09-19: the SAME exe sounded right when started by one launcher and wrong
// when started from a desktop shortcut (RX audio pitch off). What the output negotiated on each launch -
// and who launched it - was thrown away (std::cerr goes nowhere in the GUI build), so a good and a bad
// launch could not be compared. This appends one line per open to
// %APPDATA%\Transmission One SDR\Transmission One SDR\audio_open.log (bounded to ~256 KB, path updated 2026-10-03
// when the org folder was renamed off "68CT080" - see main.cpp's own setOrganizationName remarks). Logging only -
// no behaviour change.
std::string LaunchContext() {
    const DWORD pid = GetCurrentProcessId();
    DWORD ppid = 0;
    std::string parent = "?";
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                if (pe.th32ProcessID == pid) { ppid = pe.th32ParentProcessID; break; }
            } while (Process32NextW(snap, &pe));
        }
        if (ppid != 0) {
            pe.dwSize = sizeof(pe);
            if (Process32FirstW(snap, &pe)) {
                do {
                    if (pe.th32ProcessID == ppid) { parent = WideToUtf8(pe.szExeFile); break; }
                } while (Process32NextW(snap, &pe));
            }
        }
        CloseHandle(snap);
    }
    char cwd[MAX_PATH] = {0};
    GetCurrentDirectoryA(MAX_PATH, cwd);
    char exe[MAX_PATH] = {0};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    char buf[MAX_PATH * 2 + 128];
    std::snprintf(buf, sizeof(buf), "parent=%s(%lu) priority=0x%lx cwd=%s exe=%s", parent.c_str(),
                  static_cast<unsigned long>(ppid), static_cast<unsigned long>(GetPriorityClass(GetCurrentProcess())), cwd, exe);
    return buf;
}

void AppendAudioOpenLog(const std::string& text) {
    char* appdata = nullptr;
    size_t len = 0;
    if (_dupenv_s(&appdata, &len, "APPDATA") != 0 || !appdata) return;
    const std::string base = std::string(appdata) + "\\Transmission One SDR";
    std::free(appdata);
    CreateDirectoryA(base.c_str(), nullptr);
    const std::string dir = base + "\\Transmission One SDR";
    CreateDirectoryA(dir.c_str(), nullptr);
    const std::string path = dir + "\\audio_open.log";
    WIN32_FILE_ATTRIBUTE_DATA attrs{};
    if (GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &attrs) && attrs.nFileSizeLow > 256 * 1024) DeleteFileA(path.c_str());
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "ab") != 0 || !f) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d pid=%lu %s\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                 static_cast<unsigned long>(GetCurrentProcessId()), text.c_str());
    std::fclose(f);
}

void NegotiateDevice(
    WasapiPlayer::Impl& impl, const std::string& deviceId, std::string& outDeviceName, int& outDeviceSampleRate,
    int& outDeviceChannels, bool exclusive, int bufferMs) {
    // Real bug found 2026-09-07 (this session's continuation of
    // a project note - a genuine,
    // never-root-caused STATUS_HEAP_CORRUPTION seen right after the
    // Activate-fallback path below succeeded and WasapiPlayer/WasapiCapture
    // construction completed, before OnConnected ran): this used to call
    // CoUninitialize() below once negotiation finished, on the theory that
    // "the render thread does its own separate CoInitializeEx" (see this
    // function's own header remarks) makes that safe. It ISN'T - COM's own
    // documentation is explicit that "object, class, and interface
    // pointers... may not be valid if used after the apartment is
    // uninitialized," and CoUninitialize on this thread can tear down the
    // WHOLE PROCESS'S multi-threaded apartment (not just this thread's
    // membership in it) if this negotiating thread happens to be the only
    // one currently holding an MTA reference - exactly the case right after
    // Connect when this is the first/only WASAPI object being stood up.
    // The audioClient/renderClient this function just created would then be
    // torn down out from under the constructor, moments before
    // RenderThreadMain spawns and starts using them - a real, mechanistic
    // explanation for the exact "heap corruption right after construction
    // completed" symptom. Fix: never call CoUninitialize here at all. This
    // function always runs on a thread (ConnectWorker's _connectThread in
    // every real call site) that either exits soon after (Windows cleans up
    // per-thread COM state automatically on thread exit - a normal, safe,
    // widely-used pattern, not a leak) or is reused for a later connect
    // attempt (where CoInitializeEx simply returns S_FALSE, itself
    // harmless). RenderThreadMain's OWN CoInitializeEx/CoUninitialize pair
    // (this file's own RenderThreadMain, further down) is untouched - it's
    // correctly balanced 1:1 on that thread's own full lifetime, which is
    // the actual owner of these COM objects from here on.
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) ThrowIfFailed(hr, "CoInitializeEx (negotiation)");

    ThrowIfFailed(
        CoCreateInstance(
            __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
            reinterpret_cast<void**>(impl.enumerator.ReleaseAndGetAddressOf())),
        "CoCreateInstance(MMDeviceEnumerator)");

    // A specific device was requested (see WasapiPlayer's own deviceId
    // remarks) - try it first, but fall back to the default endpoint below
    // if it no longer resolves (e.g. unplugged since it was saved), rather
    // than throwing and leaving this app with no audio output at all.
    HRESULT specificDeviceHr = E_FAIL;
    if (!deviceId.empty()) {
        specificDeviceHr = impl.enumerator->GetDevice(Utf8ToWide(deviceId).c_str(), impl.device.ReleaseAndGetAddressOf());
    }

    if (deviceId.empty() || FAILED(specificDeviceHr)) {
        // Explicitly the DEFAULT MULTIMEDIA RENDER endpoint - see
        // WasapiPlayer's own class remarks (matches Windows Settings >
        // Sound > Output, unlike WinMM's arbitrary device-0 enumeration
        // order - the real bug this preserves the fix for).
        ThrowIfFailed(
            impl.enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, impl.device.ReleaseAndGetAddressOf()),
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

    // Real bug fix, 2026-08-21 (user-reported "Connect failed: WASAPI:
    // IMMDevice::Activate(IAudioClient) failed" - once the hr=0x... display
    // bug just above was fixed, this decoded to the genuine
    // AUDCLNT_E_DEVICE_INVALIDATED, 0x88890004). The fallback just above
    // only covers a stale device ID that doesn't even resolve via
    // GetDevice() - a device that DOES resolve but has since been
    // disconnected/reconfigured/disabled (a real, ordinary thing to happen
    // to a saved device between sessions) still reached Activate() and
    // threw, defeating this whole class's own documented "never leave
    // this app with no audio" intent. If a SPECIFIC device was requested
    // and its own Activate() fails for ANY reason, re-resolve the DEFAULT
    // endpoint and retry once, same fallback the stale-ID case already
    // gets - only actually throws (and leaves the app with no audio) if
    // even the system's own default device won't activate.
    HRESULT activateHr = impl.device->Activate(
        __uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(impl.audioClient.ReleaseAndGetAddressOf()));
    if (FAILED(activateHr) && !deviceId.empty() && SUCCEEDED(specificDeviceHr)) {
        std::cerr << "[WasapiPlayer] Activate failed on requested device (hr=0x" << std::hex
                   << static_cast<unsigned>(activateHr) << std::dec << "), falling back to default endpoint\n";
        ThrowIfFailed(
            impl.enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, impl.device.ReleaseAndGetAddressOf()),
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

    // bufferMs buffer (100ms default), event-driven -
    // bufferMs itself is now caller-configurable (2026-08-23,
    // see WasapiPlayer's own constructor remarks - real reference-
    // implementation VAC Buffer Size equivalent). WASAPI shared mode only reliably accepts the
    // device's own mix format (passed straight through here, unmodified) -
    // see WasapiPlayer's own remarks.
    const REFERENCE_TIME BufferDuration100ns = static_cast<REFERENCE_TIME>(bufferMs) * 10000; // ms -> 100ns units
    bool openedExclusive = false;
    HRESULT exclusiveHrForLog = S_OK; // logging only
    if (exclusive) {
        // Exclusive mode, 2026-08-17 - see WasapiPlayer's own constructor
        // remarks. Real WASAPI exclusive-mode requirement: the periods
        // (buffer duration) must be an integer multiple of
        // GetDevicePeriod's own minimum, unlike shared mode's more
        // forgiving Initialize - a plain 100ms request that worked fine
        // in shared mode can legitimately fail exclusive with
        // AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED or AUDCLNT_E_UNSUPPORTED_FORMAT
        // (the mix format shared mode returns isn't guaranteed
        // exclusive-compatible either) - both are real, expected failure
        // modes here, not bugs, hence the graceful fallback below rather
        // than a hard throw.
        REFERENCE_TIME defaultPeriod = 0, minPeriod = 0;
        HRESULT periodHr = impl.audioClient->GetDevicePeriod(&defaultPeriod, &minPeriod);
        HRESULT exclusiveHr = SUCCEEDED(periodHr)
            ? impl.audioClient->Initialize(
                  AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, defaultPeriod, defaultPeriod,
                  impl.mixFormat, nullptr)
            : periodHr;
        exclusiveHrForLog = exclusiveHr;
        if (SUCCEEDED(exclusiveHr)) {
            openedExclusive = true;
        } else {
            std::cerr << "[WasapiPlayer] Exclusive mode failed (hr=0x" << std::hex
                       << static_cast<unsigned>(exclusiveHr) << std::dec << "), falling back to shared mode\n";
            // A failed exclusive Initialize call can leave the IAudioClient
            // in a state that refuses a second Initialize - re-activate a
            // fresh one before retrying shared, same device.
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

    {
        char line[512];
        std::snprintf(line, sizeof(line),
                      "output open: dev=\"%s\" requestedExclusive=%d openedExclusive=%d exclusiveHr=0x%08x mixRate=%d ch=%d bits=%d tag=0x%x bufferMs=%d %s",
                      outDeviceName.c_str(), exclusive ? 1 : 0, openedExclusive ? 1 : 0, static_cast<unsigned>(exclusiveHrForLog),
                      outDeviceSampleRate, outDeviceChannels, impl.mixFormat ? impl.mixFormat->wBitsPerSample : 0,
                      impl.mixFormat ? impl.mixFormat->wFormatTag : 0, bufferMs, "");
        AppendAudioOpenLog(std::string(line) + LaunchContext());
    }

    impl.renderEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!impl.renderEvent) throw std::runtime_error("WASAPI: CreateEventW failed");
    ThrowIfFailed(impl.audioClient->SetEventHandle(impl.renderEvent), "SetEventHandle");

    ThrowIfFailed(
        impl.audioClient->GetService(
            __uuidof(IAudioRenderClient), reinterpret_cast<void**>(impl.renderClient.ReleaseAndGetAddressOf())),
        "GetService(IAudioRenderClient)");

    ThrowIfFailed(impl.audioClient->GetBufferSize(&impl.bufferFrameCount), "GetBufferSize");

    // No CoUninitialize() here - see this function's own remarks up top.
}

} // namespace

WasapiPlayer::WasapiPlayer(int sourceSampleRate, const std::string& deviceId, bool exclusive, int sourceChannels, int bufferMs)
    : _sourceSampleRate(sourceSampleRate), _sourceChannels(sourceChannels), _impl(new Impl()) {
    // Audit finding 2026-08-29: NegotiateDevice has many real ThrowIfFailed
    // call sites (e.g. both the requested device and the system default
    // endpoint failing to Activate) that are reachable in practice against
    // a flaky/invalidated device. If it throws, this constructor used to
    // exit before ~WasapiPlayer() ever ran, permanently leaking _impl -
    // including any live COM device/client references it already
    // acquired. AsioDuplexDevice already gets this right (explicit delete
    // before every rethrow); mirrored here with a single catch instead of
    // touching every throw site inside NegotiateDevice - same cleanup the
    // destructor already does.
    try {
        NegotiateDevice(*_impl, deviceId, _deviceName, _deviceSampleRate, _deviceChannels, exclusive, bufferMs);
    } catch (...) {
        if (_impl->mixFormat) CoTaskMemFree(_impl->mixFormat);
        if (_impl->renderEvent) CloseHandle(_impl->renderEvent);
        delete _impl;
        throw;
    }
    if (_sourceSampleRate != _deviceSampleRate) {
        for (int ch = 0; ch < _sourceChannels; ++ch)
            _resamplers.push_back(std::make_unique<hl2::freedv::Resampler>(_sourceSampleRate, _deviceSampleRate));
        _resampleIn.resize(static_cast<size_t>(_sourceChannels));
        _resampleOut.resize(static_cast<size_t>(_sourceChannels));
    }
    _renderThread = std::thread([this] { RenderThreadMain(); });
}

WasapiPlayer::~WasapiPlayer() {
    _stopping = true;
    if (_renderThread.joinable()) _renderThread.join();

    if (_impl->mixFormat) CoTaskMemFree(_impl->mixFormat);
    if (_impl->renderEvent) CloseHandle(_impl->renderEvent);
    delete _impl;
}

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

void WasapiPlayer::RenderThreadMain() {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool comInitializedHere = SUCCEEDED(hr);
    const ProAudioThread proAudio;   // the multimedia scheduler looks after this thread (finding 4, 2026-12-14)

    // Pre-fill with silence before Start() - standard WASAPI practice to
    // avoid an initial glitch/underrun right as the stream begins.
    BYTE* data = nullptr;
    if (SUCCEEDED(_impl->renderClient->GetBuffer(_impl->bufferFrameCount, &data))) {
        _impl->renderClient->ReleaseBuffer(_impl->bufferFrameCount, AUDCLNT_BUFFERFLAGS_SILENT);
    }

    hr = _impl->audioClient->Start();
    if (FAILED(hr)) {
        std::cerr << "[WasapiPlayer] IAudioClient::Start failed, hr=0x" << std::hex << static_cast<unsigned>(hr) << "\n";
        if (comInitializedHere) CoUninitialize();
        return;
    }

    std::vector<float> scratch;
    ULONGLONG statStart = 0, statNext = 0; int statLogs = 0;
    // Underruns for the whole session (finding 5, 2026-12-14): the first minute is in the rate-stats lines; after that a line is
    // written when the count has risen, at most every 10 s, so a later dropout leaves a trace. The log file is size limited.
    ULONGLONG dropNext = 0, loggedUnderruns = 0;

    while (!_stopping.load()) {
        DWORD waitResult = WaitForSingleObject(_impl->renderEvent, 200);
        if (_stopping.load()) break;
        if (waitResult != WAIT_OBJECT_0) continue; // timeout - loop back and check _stopping again

        uint32_t padding = 0;
        if (FAILED(_impl->audioClient->GetCurrentPadding(&padding))) continue;
        uint32_t framesAvailable = _impl->bufferFrameCount - padding;
        if (framesAvailable == 0) continue;

        BYTE* buffer = nullptr;
        if (FAILED(_impl->renderClient->GetBuffer(framesAvailable, &buffer))) continue;

        auto* floatBuffer = reinterpret_cast<float*>(buffer);
        scratch.assign(static_cast<size_t>(framesAvailable) * static_cast<size_t>(_deviceChannels), 0.0f);
        size_t framesFilled = PullResampledInto(scratch.data(), framesAvailable, _deviceChannels);
        _statPulledFrames += framesFilled;
        if (framesFilled < framesAvailable) ++_statUnderrunCalls;
        {
            const auto now = GetTickCount64();
            if (statNext == 0) { statStart = now; statNext = now + 5000; }
            if (now >= statNext && statLogs < 12) {
                ++statLogs; statNext = now + 5000;
                char sl[256];
                std::snprintf(sl, sizeof(sl), "rate-stats t=%.1fs enqueuedFrames=%llu (%.0f/s) pulledFrames=%llu (%.0f/s) underrunCalls=%llu srcRate=%d devRate=%d",
                              (now - statStart) / 1000.0, (unsigned long long)_statEnqueuedFrames.load(), _statEnqueuedFrames.load() * 1000.0 / (now - statStart),
                              (unsigned long long)_statPulledFrames.load(), _statPulledFrames.load() * 1000.0 / (now - statStart),
                              (unsigned long long)_statUnderrunCalls.load(), _sourceSampleRate, _deviceSampleRate);
                AppendAudioOpenLog(sl);
            }
        }
        {
            const ULONGLONG underruns = _statUnderrunCalls.load();
            const auto now = GetTickCount64();
            if (underruns > loggedUnderruns && now >= dropNext && statLogs >= 12) {
                char dl[160];
                std::snprintf(dl, sizeof(dl), "underruns t=%.0fs total=%llu (+%llu since the last line)", (now - statStart) / 1000.0,
                              static_cast<unsigned long long>(underruns), static_cast<unsigned long long>(underruns - loggedUnderruns));
                AppendAudioOpenLog(dl);
                loggedUnderruns = underruns;
                dropNext = now + 10000;
            }
        }
        std::copy(scratch.begin(), scratch.end(), floatBuffer);

        DWORD flags = framesFilled == 0 ? AUDCLNT_BUFFERFLAGS_SILENT : 0;
        _impl->renderClient->ReleaseBuffer(framesAvailable, flags);
    }

    _impl->audioClient->Stop();
    if (comInitializedHere) CoUninitialize();
}

} // namespace hl2::audio
