// t1-rx888-helper: runs an RX-888 for Transmission One SDR (README.md).
#include <cwchar>
#include <memory>

#include "server.hpp"
#include "hl2/rx888/receiver.hpp"

int wmain(int argc, wchar_t** argv) {
    hl2::rx888::Receiver::Config config;
    if (const auto v = t1helper::Option(argc, argv, L"--vga"); !v.empty()) config.vga = static_cast<int>(std::wcstol(v.c_str(), nullptr, 10));
    if (const auto v = t1helper::Option(argc, argv, L"--rate"); !v.empty()) config.adcRateHz = static_cast<std::uint32_t>(std::wcstoul(v.c_str(), nullptr, 10));
    config.firmware = std::filesystem::path(t1helper::Option(argc, argv, L"--firmware"));

    hl2::rx888::Receiver receiver(config);
    t1helper::Radio radio;
    radio.open = [&](std::string* error, std::string* details) {
        if (!receiver.Open(error)) return false;
        *details = std::to_string(receiver.Info().firmwareMajor);
        return true;
    };
    radio.onOverload = [&](std::function<void(bool)> callback) { receiver.OnOverloadChanged(std::move(callback)); };
    radio.start = [&](int count, std::function<void(const t1helper::Radio::Batch&)> deliver, std::string* error) {
        return receiver.Start(count, std::move(deliver), error);
    };
    radio.stop = [&] { receiver.Stop(); };
    radio.frequency = [&](int r, std::uint32_t hz) { receiver.SetFrequencyHz(r, hz); };
    radio.attenuation = [&](int db) { receiver.SetAttenuationDb(db); };
    return t1helper::Serve(radio);
}
