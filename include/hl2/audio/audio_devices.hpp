#pragma once

#include <string>
#include <vector>

// New 2026-08-06, opening up the device SELECTION capability neither
// WasapiPlayer nor WasapiCapture had before (both always used the system
// default endpoint - see each class's own header remarks). Enumeration is
// a separate small module rather than static methods on those classes so
// GUI code (the Settings drawer's new Audio tab) can populate device lists
// without needing to construct/tear down a live WasapiPlayer/WasapiCapture
// just to ask "what's available" - listing devices opens no audio stream
// at all, unlike constructing either of those classes.
namespace hl2::audio {

/// One enumerated WASAPI endpoint. `id` is the opaque endpoint ID string
/// (IMMDevice::GetId()) - pass it straight to WasapiPlayer/WasapiCapture's
/// own `deviceId` constructor parameter to select it; `name` is the
/// friendly name (PKEY_Device_FriendlyName) for UI display only.
struct AudioDeviceInfo {
    std::string id;
    std::string name;
};

/// Enumerates active WASAPI render (output) endpoints - the same list
/// Windows Settings > Sound > Output shows. Throws std::runtime_error on a
/// genuine COM failure (not on "zero devices found", which returns an
/// empty vector).
[[nodiscard]] std::vector<AudioDeviceInfo> ListOutputDevices();

/// Enumerates active WASAPI capture (input) endpoints - the same list
/// Windows Settings > Sound > Input shows.
[[nodiscard]] std::vector<AudioDeviceInfo> ListInputDevices();

} // namespace hl2::audio
