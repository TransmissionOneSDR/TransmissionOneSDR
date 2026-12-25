#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "hl2/helper/client.hpp"
#include "hl2/rtlsdr/receiver.hpp"   // Receiver::Config
#include "hl2/rx888/receiver.hpp"    // Receiver::Config, Pipeline::Batch

// The app's side of the RX-888 and RTL-SDR helper programs (usb_helpers/), which are optional parts of the installer. The receivers
// themselves (hl2::rx888::Receiver, hl2::rtlsdr::Receiver) run inside the helpers.
namespace hl2::helper {

class RtlSdrReceiver {
public:
    using Callback = hl2::rtlsdr::Receiver::Callback;
    /// `helperPath` empty: rtlsdr\t1-rtlsdr-helper.exe in the program's own folder. `library` empty: rtlsdr.dll beside the helper.
    RtlSdrReceiver(hl2::rtlsdr::Receiver::Config config, std::wstring library, std::wstring helperPath = {});

    [[nodiscard]] bool Open(std::string* error) { return _client.Open(error); }
    [[nodiscard]] bool Start(Callback callback, std::string* error);
    void Stop() { _client.Stop(); }
    void SetFrequencyHz(std::uint32_t hz) { _client.Send("freq " + std::to_string(hz)); }
    void SetAttenuationDb(int db) { _client.Send("atten " + std::to_string(db)); }
    void OnOverloadChanged(std::function<void(bool)> callback) { _client.OnOverloadChanged(std::move(callback)); }

private:
    Client _client;
};

class Rx888Receiver {
public:
    using Callback = hl2::rx888::Pipeline::Callback;
    /// `helperPath` empty: rx888\t1-rx888-helper.exe in the program's own folder.
    explicit Rx888Receiver(hl2::rx888::Receiver::Config config, std::wstring helperPath = {});

    [[nodiscard]] bool Open(std::string* error);
    [[nodiscard]] bool Start(int receiverCount, Callback callback, std::string* error);
    void Stop() { _client.Stop(); }
    void SetFrequencyHz(int receiver, double hz);   // receiver 0 or 1
    void SetAttenuationDb(int db) { _client.Send("atten " + std::to_string(db)); }
    void OnOverloadChanged(std::function<void(bool)> callback) { _client.OnOverloadChanged(std::move(callback)); }
    [[nodiscard]] int FirmwareMajor() const { return _firmwareMajor; }

private:
    Client _client;
    int _firmwareMajor = 0;
};

} // namespace hl2::helper
