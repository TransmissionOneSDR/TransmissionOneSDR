#include "hl2/rx888/usb_device.hpp"

#include <algorithm>
#include <cwctype>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>
#include <winusb.h>

namespace hl2::rx888 {

namespace {

constexpr int kReadsInFlight = 16;
constexpr ULONG kReadBytes = 65536;   // a multiple of the 1024-byte bulk packet

void SetError(std::string* error, const char* what) {
    if (!error) return;
    *error = std::string(what) + " (Windows error " + std::to_string(GetLastError()) + ")";
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

// The device interface GUIDs a WinUSB-bound device registers (stored by its driver package under "DeviceInterfaceGUIDs").
std::vector<GUID> InterfaceGuidsFor(const wchar_t* hardwareIdPart) {
    std::vector<GUID> guids;
    HDEVINFO set = SetupDiGetClassDevsW(nullptr, L"USB", nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) return guids;
    SP_DEVINFO_DATA data{};
    data.cbSize = sizeof(data);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &data); ++i) {
        wchar_t ids[1024] = {};
        if (!SetupDiGetDeviceRegistryPropertyW(set, &data, SPDRP_HARDWAREID, nullptr, reinterpret_cast<PBYTE>(ids), sizeof(ids) - 2, nullptr)) continue;
        bool match = false;
        for (const wchar_t* p = ids; *p; p += wcslen(p) + 1) {
            if (Lower(p).find(hardwareIdPart) != std::wstring::npos) match = true;
        }
        if (!match) continue;
        HKEY key = SetupDiOpenDevRegKey(set, &data, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
        if (key == INVALID_HANDLE_VALUE) continue;
        wchar_t value[1024] = {};
        DWORD size = sizeof(value) - 2, type = 0;
        if (RegQueryValueExW(key, L"DeviceInterfaceGUIDs", nullptr, &type, reinterpret_cast<LPBYTE>(value), &size) == ERROR_SUCCESS &&
            (type == REG_MULTI_SZ || type == REG_SZ)) {
            for (const wchar_t* p = value; *p; p += wcslen(p) + 1) {
                GUID g;
                if (SUCCEEDED(CLSIDFromString(p, &g))) guids.push_back(g);
            }
        }
        RegCloseKey(key);
    }
    SetupDiDestroyDeviceInfoList(set);
    return guids;
}

} // namespace

UsbDevice::~UsbDevice() { Close(); }

bool UsbDevice::IsOpen() const { return _winusb != nullptr; }

std::vector<UsbDeviceInfo> UsbDevice::Enumerate() {
    std::vector<UsbDeviceInfo> found;
    struct Variant {
        const wchar_t* idPart;
        std::uint16_t pid;
    };
    for (const Variant& v : {Variant{L"vid_04b4&pid_00f1", kRunningProductId}, Variant{L"vid_04b4&pid_00f3", kBootloaderProductId}}) {
        for (const GUID& guid : InterfaceGuidsFor(v.idPart)) {
            HDEVINFO set = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
            if (set == INVALID_HANDLE_VALUE) continue;
            SP_DEVICE_INTERFACE_DATA iface{};
            iface.cbSize = sizeof(iface);
            for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &guid, i, &iface); ++i) {
                DWORD needed = 0;
                SetupDiGetDeviceInterfaceDetailW(set, &iface, nullptr, 0, &needed, nullptr);
                std::vector<std::uint8_t> buffer(needed);
                auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());
                detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
                if (!SetupDiGetDeviceInterfaceDetailW(set, &iface, detail, needed, nullptr, nullptr)) continue;
                const std::wstring path = detail->DevicePath;
                if (Lower(path).find(v.idPart) == std::wstring::npos) continue;
                found.push_back({path, v.pid});
            }
            SetupDiDestroyDeviceInfoList(set);
        }
    }
    return found;
}

bool UsbDevice::Open(const UsbDeviceInfo& device, std::string* error) {
    Close();
    HANDLE file = CreateFileW(device.path.c_str(), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_WRITE | FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        SetError(error, "Could not open the RX-888 (is another program using it?)");
        return false;
    }
    WINUSB_INTERFACE_HANDLE winusb = nullptr;
    if (!WinUsb_Initialize(file, &winusb)) {
        SetError(error, "The RX-888 is not bound to the WinUSB driver");
        CloseHandle(file);
        return false;
    }
    _file = file;
    _winusb = winusb;
    return true;
}

void UsbDevice::Close() {
    StopStreaming();
    if (_winusb) WinUsb_Free(static_cast<WINUSB_INTERFACE_HANDLE>(_winusb));
    if (_file) CloseHandle(static_cast<HANDLE>(_file));
    _winusb = nullptr;
    _file = nullptr;
}

bool UsbDevice::Control(const ControlRequest& request, std::vector<std::uint8_t>* reply, std::string* error) {
    if (!_winusb) {
        if (error) *error = "The RX-888 is not open";
        return false;
    }
    WINUSB_SETUP_PACKET setup{};
    setup.RequestType = static_cast<UCHAR>(0x40 | (request.deviceToHost ? 0x80 : 0x00));   // vendor, device-level
    setup.Request = static_cast<UCHAR>(request.request);
    setup.Value = request.value;
    setup.Index = request.index;
    ULONG transferred = 0;
    BOOL ok = FALSE;
    if (request.deviceToHost) {
        std::vector<std::uint8_t> buffer(request.inLength);
        setup.Length = request.inLength;
        ok = WinUsb_ControlTransfer(static_cast<WINUSB_INTERFACE_HANDLE>(_winusb), setup, buffer.data(), static_cast<ULONG>(buffer.size()), &transferred, nullptr);
        if (ok && reply) reply->assign(buffer.begin(), buffer.begin() + transferred);
    } else {
        setup.Length = static_cast<USHORT>(request.data.size());
        std::vector<std::uint8_t> payload = request.data;
        ok = WinUsb_ControlTransfer(static_cast<WINUSB_INTERFACE_HANDLE>(_winusb), setup, payload.data(), static_cast<ULONG>(payload.size()), &transferred, nullptr);
    }
    if (!ok) SetError(error, "A control transfer to the RX-888 failed");
    return ok != FALSE;
}

bool UsbDevice::UploadFirmware(const Fx3Image& image, std::string* error) {
    if (!_winusb) {
        if (error) *error = "The RX-888 is not open";
        return false;
    }
    for (const BootTransfer& t : BuildBootTransfers(image)) {
        WINUSB_SETUP_PACKET setup{};
        setup.RequestType = 0x40;   // vendor, host to device
        setup.Request = kBootloaderRequest;
        setup.Value = t.value;
        setup.Index = t.index;
        setup.Length = static_cast<USHORT>(t.data.size());
        std::vector<std::uint8_t> payload = t.data;
        ULONG transferred = 0;
        const BOOL ok = WinUsb_ControlTransfer(static_cast<WINUSB_INTERFACE_HANDLE>(_winusb), setup, payload.empty() ? nullptr : payload.data(),
                                               static_cast<ULONG>(payload.size()), &transferred, nullptr);
        // The final transfer starts the program, so the chip may drop off the bus before answering: only earlier failures are errors.
        if (!ok && !payload.empty()) {
            SetError(error, "The firmware upload to the RX-888 failed");
            return false;
        }
    }
    return true;
}

bool UsbDevice::StartStreaming(SampleCallback onSamples, std::string* error) {
    if (!_winusb) {
        if (error) *error = "The RX-888 is not open";
        return false;
    }
    StopStreaming();
    UCHAR raw = 1;
    WinUsb_SetPipePolicy(static_cast<WINUSB_INTERFACE_HANDLE>(_winusb), kStreamEndpoint, RAW_IO, sizeof(raw), &raw);
    ULONG timeout = 0;   // reads wait as long as the device needs
    WinUsb_SetPipePolicy(static_cast<WINUSB_INTERFACE_HANDLE>(_winusb), kStreamEndpoint, PIPE_TRANSFER_TIMEOUT, sizeof(timeout), &timeout);
    _stop = false;
    _readErrors = 0;
    _thread = std::thread([this, cb = std::move(onSamples)]() mutable { StreamLoop(std::move(cb)); });
    return true;
}

void UsbDevice::StopStreaming() {
    _stop = true;
    if (_winusb) WinUsb_AbortPipe(static_cast<WINUSB_INTERFACE_HANDLE>(_winusb), kStreamEndpoint);
    if (_thread.joinable()) _thread.join();
}

void UsbDevice::StreamLoop(SampleCallback onSamples) {
    auto handle = static_cast<WINUSB_INTERFACE_HANDLE>(_winusb);
    std::vector<std::vector<std::uint8_t>> buffers(kReadsInFlight, std::vector<std::uint8_t>(kReadBytes));
    std::vector<OVERLAPPED> overlapped(kReadsInFlight);
    std::vector<bool> pending(kReadsInFlight, false);   // the read of this slot is in flight
    for (auto& ov : overlapped) {
        ZeroMemory(&ov, sizeof(OVERLAPPED));
        ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);   // created once and reused for every read of the slot
    }
    // Starts the read of one slot. False when the device refused (it was unplugged or the pipe stalled).
    auto submit = [&](int i) {
        OVERLAPPED& ov = overlapped[static_cast<size_t>(i)];
        ResetEvent(ov.hEvent);
        ov.Internal = ov.InternalHigh = 0;
        if (!WinUsb_ReadPipe(handle, kStreamEndpoint, buffers[static_cast<size_t>(i)].data(), kReadBytes, nullptr, &ov) && GetLastError() != ERROR_IO_PENDING) {
            ++_readErrors;
            return false;
        }
        pending[static_cast<size_t>(i)] = true;
        return true;
    };
    bool healthy = true;
    for (int i = 0; i < kReadsInFlight && healthy; ++i) healthy = submit(i);
    int next = 0;
    while (healthy && !_stop.load()) {
        OVERLAPPED& ov = overlapped[static_cast<size_t>(next)];
        // Wait in short steps so a stop request (or a dead device) is noticed instead of blocking for ever.
        const DWORD wait = WaitForSingleObject(ov.hEvent, 200);
        if (wait == WAIT_TIMEOUT) continue;
        pending[static_cast<size_t>(next)] = false;
        DWORD got = 0;
        if (wait == WAIT_OBJECT_0 && WinUsb_GetOverlappedResult(handle, &ov, &got, FALSE)) {
            if (got >= 2) onSamples(std::span<const std::int16_t>(reinterpret_cast<const std::int16_t*>(buffers[static_cast<size_t>(next)].data()), got / 2));
        } else if (!_stop.load()) {
            ++_readErrors;
            healthy = false;   // a failed read means the stream is broken (device gone); end it rather than spin
            break;
        }
        if (_stop.load() || !submit(next)) break;
        next = (next + 1) % kReadsInFlight;
    }
    WinUsb_AbortPipe(handle, kStreamEndpoint);   // cancel what is still in flight, then wait for it so the buffers may go away
    for (int i = 0; i < kReadsInFlight; ++i) {
        OVERLAPPED& ov = overlapped[static_cast<size_t>(i)];
        if (pending[static_cast<size_t>(i)]) {
            DWORD ignored = 0;
            WinUsb_GetOverlappedResult(handle, &ov, &ignored, TRUE);   // until the cancel has finished: the buffers are freed on return
        }
        CloseHandle(ov.hEvent);
    }
}

} // namespace hl2::rx888
