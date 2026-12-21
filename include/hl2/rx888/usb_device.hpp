#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "hl2/rx888/fx3_image.hpp"
#include "hl2/rx888/protocol.hpp"

// The RX-888's USB connection through Windows' own WinUSB (no extra library to download). The device must be bound to the WinUSB driver
// (the common way is Zadig, or an installer-provided driver package); a device with another driver is not found. Not yet tried against a
// real unit - written from the Windows WinUSB API and the published firmware protocol (see docs/RESEARCH_RX888.md).
namespace hl2::rx888 {

struct UsbDeviceInfo {
    std::wstring path;
    std::uint16_t productId = 0;   // kBootloaderProductId or kRunningProductId
};

class UsbDevice {
public:
    UsbDevice() = default;
    ~UsbDevice();
    UsbDevice(const UsbDevice&) = delete;
    UsbDevice& operator=(const UsbDevice&) = delete;

    /// RX-888 / FX3 devices that are plugged in and bound to WinUSB (bootloader or running firmware).
    [[nodiscard]] static std::vector<UsbDeviceInfo> Enumerate();

    [[nodiscard]] bool Open(const UsbDeviceInfo& device, std::string* error);
    void Close();
    [[nodiscard]] bool IsOpen() const;

    /// A vendor control transfer to the running firmware (see protocol.hpp). For an IN request `reply` receives the bytes.
    [[nodiscard]] bool Control(const ControlRequest& request, std::vector<std::uint8_t>* reply, std::string* error);
    /// The bootloader transfers of an image upload (fx3_image.hpp). After the last one the chip restarts and shows up again with the running id.
    [[nodiscard]] bool UploadFirmware(const Fx3Image& image, std::string* error);

    using SampleCallback = std::function<void(std::span<const std::int16_t>)>;
    /// Keeps several bulk reads in flight on a worker thread and hands every block of 16-bit ADC samples to `onSamples` (called on that thread).
    [[nodiscard]] bool StartStreaming(SampleCallback onSamples, std::string* error);
    void StopStreaming();
    /// Reads that completed with an error since StartStreaming (a nonzero value means samples were lost).
    [[nodiscard]] std::uint64_t ReadErrors() const { return _readErrors.load(); }

private:
    void StreamLoop(SampleCallback onSamples);

    void* _file = nullptr;      // the device handle
    void* _winusb = nullptr;    // the WinUSB interface handle
    std::thread _thread;
    std::atomic<bool> _stop{false};
    std::atomic<std::uint64_t> _readErrors{0};
};

} // namespace hl2::rx888
