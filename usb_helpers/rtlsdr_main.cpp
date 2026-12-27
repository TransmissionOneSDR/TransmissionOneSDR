// t1-rtlsdr-helper: runs an RTL-SDR dongle for Transmission One SDR (README.md).
#include <cwchar>
#include <filesystem>
#include <memory>

#include "server.hpp"
#include "hl2/rtlsdr/receiver.hpp"

int wmain(int argc, wchar_t** argv) {
    hl2::rtlsdr::Receiver::Config config;
    if (const auto v = t1helper::Option(argc, argv, L"--gain"); !v.empty()) config.gainTenthDb = static_cast<int>(std::wcstol(v.c_str(), nullptr, 10));
    if (const auto v = t1helper::Option(argc, argv, L"--ppm"); !v.empty()) config.ppm = static_cast<int>(std::wcstol(v.c_str(), nullptr, 10));
    config.biasTee = t1helper::Option(argc, argv, L"--bias") == L"1";
    const std::filesystem::path library = t1helper::Option(argc, argv, L"--library");

    std::unique_ptr<hl2::rtlsdr::Receiver> receiver;
    std::function<void(bool)> overload;
    t1helper::Radio radio;
    radio.open = [&](std::string* error, std::string*) {
        hl2::rtlsdr::Api api;
        if (!hl2::rtlsdr::Api::Load(library, &api, error)) return false;
        receiver = std::make_unique<hl2::rtlsdr::Receiver>(api, config);
        return receiver->Open(error);
    };
    radio.onOverload = [&](std::function<void(bool)> callback) { receiver->OnOverloadChanged(std::move(callback)); };
    radio.start = [&](int, std::function<void(const t1helper::Radio::Batch&)> deliver, std::string* error) {
        return receiver->Start([deliver = std::move(deliver)](const std::vector<hl2::protocol2::IqSampleF>& s) { deliver({s}); }, error);
    };
    radio.stop = [&] { receiver->Stop(); };
    radio.frequency = [&](int, std::uint32_t hz) { receiver->SetFrequencyHz(hz); };
    radio.attenuation = [&](int db) { receiver->SetAttenuationDb(db); };
    return t1helper::Serve(radio);
}
