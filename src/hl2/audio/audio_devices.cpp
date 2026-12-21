#include "hl2/audio/audio_devices.hpp"

#include <cstdio>
#include <stdexcept>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>

namespace hl2::audio {

namespace {

// Same minimal move-only COM RAII wrapper as WasapiPlayer.cpp/
// WasapiCapture.cpp - duplicated per-file rather than shared, matching
// this project's existing convention for this small a helper (see either
// of those files' own copy).
template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { Reset(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    T** ReleaseAndGetAddressOf() {
        Reset();
        return &_ptr;
    }
    T* Get() const noexcept { return _ptr; }
    T* operator->() const noexcept { return _ptr; }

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
        // identical remarks (wasapi_player.cpp) for the full story.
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

std::vector<AudioDeviceInfo> ListDevices(EDataFlow dataFlow) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool comInitializedHere = SUCCEEDED(hr);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) ThrowIfFailed(hr, "CoInitializeEx (device enumeration)");

    std::vector<AudioDeviceInfo> result;
    {
        ComPtr<IMMDeviceEnumerator> enumerator;
        ThrowIfFailed(
            CoCreateInstance(
                __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                reinterpret_cast<void**>(enumerator.ReleaseAndGetAddressOf())),
            "CoCreateInstance(MMDeviceEnumerator)");

        ComPtr<IMMDeviceCollection> collection;
        ThrowIfFailed(
            enumerator->EnumAudioEndpoints(dataFlow, DEVICE_STATE_ACTIVE, collection.ReleaseAndGetAddressOf()),
            "EnumAudioEndpoints");

        UINT count = 0;
        ThrowIfFailed(collection->GetCount(&count), "IMMDeviceCollection::GetCount");

        for (UINT i = 0; i < count; i++) {
            ComPtr<IMMDevice> device;
            if (FAILED(collection->Item(i, device.ReleaseAndGetAddressOf()))) continue;

            AudioDeviceInfo info;

            LPWSTR idWide = nullptr;
            if (SUCCEEDED(device->GetId(&idWide)) && idWide) {
                info.id = WideToUtf8(idWide);
                CoTaskMemFree(idWide);
            }

            ComPtr<IPropertyStore> props;
            if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, props.ReleaseAndGetAddressOf()))) {
                PROPVARIANT nameVar;
                PropVariantInit(&nameVar);
                if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &nameVar))) {
                    info.name = WideToUtf8(nameVar.pwszVal);
                }
                PropVariantClear(&nameVar);
            }
            if (info.name.empty()) info.name = info.id.empty() ? "(unknown device)" : info.id;

            if (!info.id.empty()) result.push_back(std::move(info));
        }
    }

    if (comInitializedHere) CoUninitialize();
    return result;
}

} // namespace

std::vector<AudioDeviceInfo> ListOutputDevices() { return ListDevices(eRender); }
std::vector<AudioDeviceInfo> ListInputDevices() { return ListDevices(eCapture); }

} // namespace hl2::audio
