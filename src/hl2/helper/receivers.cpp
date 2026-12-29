#include "hl2/helper/receivers.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace hl2::helper {

namespace {
using Samples = std::vector<hl2::protocol2::IqSampleF>;
static_assert(sizeof(hl2::protocol2::IqSampleF) == 2 * sizeof(float));

Client::Options RtlOptions(const hl2::rtlsdr::Receiver::Config& config, const std::wstring& library, std::wstring path) {
    Client::Options options;
    options.helperPath = path.empty() ? PathBesideProgram(L"rtlsdr", L"t1-rtlsdr-helper.exe") : std::move(path);
    options.arguments = L" --gain " + std::to_wstring(config.gainTenthDb) + L" --ppm " + std::to_wstring(config.ppm)
        + L" --bias " + (config.biasTee ? L"1" : L"0");
    if (!library.empty()) options.arguments += L" --library \"" + library + L"\"";
    options.name = "RTL-SDR";
    options.advice = "Unplug the dongle and plug it in again.";
    return options;
}

Client::Options Rx888Options(const hl2::rx888::Receiver::Config& config, std::wstring path) {
    Client::Options options;
    options.helperPath = path.empty() ? PathBesideProgram(L"rx888", L"t1-rx888-helper.exe") : std::move(path);
    options.arguments = L" --vga " + std::to_wstring(config.vga) + L" --rate " + std::to_wstring(config.adcRateHz);
    if (!config.firmware.empty()) options.arguments += L" --firmware \"" + config.firmware.wstring() + L"\"";
    options.name = "RX-888";
    options.advice = "Unplug the RX-888 and plug it in again.";
    return options;
}
} // namespace

RtlSdrReceiver::RtlSdrReceiver(hl2::rtlsdr::Receiver::Config config, std::wstring library, std::wstring helperPath)
    : _client(RtlOptions(config, library, std::move(helperPath))) {}

bool RtlSdrReceiver::Start(Callback callback, std::string* error) {
    return _client.Start("start 1", [callback = std::move(callback)](bool floats, const std::vector<char>& payload) {
        if (!floats) return;
        Samples block(payload.size() / sizeof(hl2::protocol2::IqSampleF));
        if (block.empty()) return;
        std::memcpy(block.data(), payload.data(), block.size() * sizeof(hl2::protocol2::IqSampleF));
        if (callback) callback(block);
    }, error);
}

Rx888Receiver::Rx888Receiver(hl2::rx888::Receiver::Config config, std::wstring helperPath)
    : _client(Rx888Options(config, std::move(helperPath))) {}

bool Rx888Receiver::Open(std::string* error) {
    std::string details;
    if (!_client.Open(error, &details)) return false;
    _firmwareMajor = std::atoi(details.c_str());
    return true;
}

bool Rx888Receiver::Start(int receiverCount, Callback callback, std::string* error) {
    const auto count = static_cast<std::size_t>(std::clamp(receiverCount, 1, 2));
    return _client.Start("start " + std::to_string(count), [count, callback = std::move(callback)](bool floats, const std::vector<char>& payload) {
        if (!floats) return;
        // All of the first receiver's samples, then all of the second's.
        const std::size_t each = payload.size() / sizeof(hl2::protocol2::IqSampleF) / count;
        if (each == 0) return;
        hl2::rx888::Pipeline::Batch batch(count, Samples(each));
        for (std::size_t r = 0; r < count; ++r)
            std::memcpy(batch[r].data(), payload.data() + r * each * sizeof(hl2::protocol2::IqSampleF), each * sizeof(hl2::protocol2::IqSampleF));
        if (callback) callback(batch);
    }, error);
}

void Rx888Receiver::SetFrequencyHz(int receiver, double hz) {
    if (receiver < 0 || receiver > 1) return;
    _client.Send("freq " + std::to_string(static_cast<std::uint32_t>(std::max(0.0, hz))) + " " + std::to_string(receiver));
}

} // namespace hl2::helper
