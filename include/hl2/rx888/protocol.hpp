#pragma once

#include <cstdint>
#include <optional>
#include <vector>

// The USB side of the RX-888 / RX-888 Mk II (Cypress/Infineon FX3 firmware "SDDC_FX3", MIT, from the open RX-888 firmware; see
// docs/RESEARCH_RX888.md). This header only describes the messages; sending them is the USB backend's job, so it can be tested
// without a device. Nothing here has been checked against a real unit yet (none has been owned) - the request codes come from the
// published firmware documentation.
namespace hl2::rx888 {

constexpr std::uint16_t kVendorId = 0x04B4;
constexpr std::uint16_t kBootloaderProductId = 0x00F3;   // FX3 with no application firmware: upload SDDC_FX3.img first
constexpr std::uint16_t kRunningProductId = 0x00F1;      // application firmware running
constexpr std::uint8_t kStreamEndpoint = 0x81;           // bulk IN
constexpr int kBulkPacketBytes = 1024;
constexpr int kDmaBufferBytes = 16384;

enum class Request : std::uint8_t {
    StartStream = 0xAA,
    StopStream = 0xAB,
    TestDevice = 0xAC,   // IN, 4 bytes
    SetGpio = 0xAD,      // OUT, 4 bytes (bit mask)
    I2cWrite = 0xAE,
    I2cRead = 0xAF,
    ResetToBootloader = 0xB1,
    StartAdcClock = 0xB2,   // OUT, 4 bytes: ADC clock in Hz (0 switches the clock off)
    GetStats = 0xB3,
    SetArgument = 0xB6,     // wValue = value, wIndex = argument id
};

enum class Argument : std::uint16_t {
    Attenuator = 10,   // PE4304 step attenuator, 0..63 (0.5 dB steps)
    Vga = 11,          // AD8370 gain amplifier, 0..255
};

struct ControlRequest {
    Request request{};
    std::uint16_t value = 0;
    std::uint16_t index = 0;
    std::vector<std::uint8_t> data;   // payload for an OUT request; for an IN request only its size matters (see `inLength`)
    bool deviceToHost = false;
    std::uint16_t inLength = 0;
};

[[nodiscard]] inline ControlRequest StartStream() { return {Request::StartStream, 0, 0, {}, false, 0}; }
[[nodiscard]] inline ControlRequest StopStream() { return {Request::StopStream, 0, 0, {}, false, 0}; }
[[nodiscard]] inline ControlRequest TestDevice() { return {Request::TestDevice, 0, 0, {}, true, 4}; }

/// Sets the ADC sample clock. The payload is the frequency in Hz, 32-bit little endian.
[[nodiscard]] inline ControlRequest SetAdcClock(std::uint32_t hz) {
    return {Request::StartAdcClock, 0, 0,
            {static_cast<std::uint8_t>(hz), static_cast<std::uint8_t>(hz >> 8), static_cast<std::uint8_t>(hz >> 16), static_cast<std::uint8_t>(hz >> 24)},
            false, 0};
}

/// The step attenuator in front of the ADC, 0..63 steps of 0.5 dB (clamped).
[[nodiscard]] inline ControlRequest SetAttenuator(int steps) {
    const int v = steps < 0 ? 0 : (steps > 63 ? 63 : steps);
    return {Request::SetArgument, static_cast<std::uint16_t>(v), static_cast<std::uint16_t>(Argument::Attenuator), {0}, false, 0};
}

/// The gain amplifier, 0..255 (clamped).
[[nodiscard]] inline ControlRequest SetVga(int value) {
    const int v = value < 0 ? 0 : (value > 255 ? 255 : value);
    return {Request::SetArgument, static_cast<std::uint16_t>(v), static_cast<std::uint16_t>(Argument::Vga), {0}, false, 0};
}

struct DeviceInfo {
    std::uint8_t hardwareId = 0;
    std::uint8_t firmwareMajor = 0;
    std::uint8_t firmwareMinor = 0;
};

/// Reads the 4-byte TestDevice reply: hardware id, firmware major, firmware minor, (request counter).
[[nodiscard]] inline std::optional<DeviceInfo> ParseTestDevice(const std::vector<std::uint8_t>& reply) {
    if (reply.size() < 3) return std::nullopt;
    return DeviceInfo{reply[0], reply[1], reply[2]};
}

/// The common ADC clock choices: a multiple of the app's 192 kHz receiver rate so the software tuner decimates by a whole number.
constexpr std::uint32_t kAdcClock64M = 64512000;     // 336 x 192 kHz
constexpr std::uint32_t kAdcClock128M = 129024000;   // 672 x 192 kHz

} // namespace hl2::rx888
