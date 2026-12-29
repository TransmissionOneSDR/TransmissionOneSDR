#include "hl2/sdrplay/receiver.hpp"

#include <atomic>
#include <cstring>

#include "hl2/helper/client.hpp"

namespace hl2::sdrplay {

namespace {
// A second receiver (the DAB window while the main window is connected, or the other way round) is refused with a clear message.
std::atomic<bool> gInUse{false};

hl2::helper::Client::Options HelperOptions(const Config& config, std::wstring path) {
    hl2::helper::Client::Options options;
    options.helperPath = path.empty() ? hl2::helper::PathBesideProgram(L"sdrplay", L"t1-sdrplay-helper.exe") : std::move(path);
    options.arguments = std::wstring(L" --mode ") + (config.adsb ? L"adsb" : config.wideband ? L"dab" : L"narrow")
        + L" --gain " + std::to_wstring(config.gainReductionDb) + L" --lna " + std::to_wstring(config.lnaState)
        + L" --antenna " + std::to_wstring(config.antenna) + L" --bias " + (config.biasTee ? L"1" : L"0")
        + L" --ppm " + std::to_wstring(config.ppm) + L" --fmnotch " + (config.fmNotch ? L"1" : L"0") + L" --dabnotch " + (config.dabNotch ? L"1" : L"0");
    options.name = "SDRplay";
    options.advice = "Restart the PC, or run RestartService.bat in SDRplay's folder.";
    return options;
}
} // namespace

struct Receiver::Impl {
    hl2::helper::Client client;
    bool holds = false;

    Impl(const Config& config, std::wstring path) : client(HelperOptions(config, std::move(path))) {}
    void Release() {
        if (holds) gInUse = false;
        holds = false;
    }
};

Receiver::Receiver(Config config, std::wstring helperPath) : _impl(std::make_unique<Impl>(config, std::move(helperPath))) {}

Receiver::~Receiver() {
    _impl->client.Stop();
    _impl->client.Close();
    _impl->Release();
}

bool Receiver::Open(std::string* error) {
    Impl& d = *_impl;
    if (d.client.IsOpen()) return true;
    const bool held = gInUse.exchange(true);
    if (held) {
        if (error) *error = "The SDRplay receiver is already in use by this program. Stop DAB Radio or the Second Receiver, or press Disconnect in the main window.";
        return false;
    }
    d.holds = true;
    if (!d.client.Open(error)) {
        d.Release();
        return false;
    }
    return true;
}

bool Receiver::Start(Callback callback, std::string* error) {
    return _impl->client.Start("start", [callback = std::move(callback)](bool, const std::vector<char>& payload) {
        std::vector<hl2::protocol2::IqSampleF> block(payload.size() / (2 * sizeof(std::int16_t)));
        for (std::size_t n = 0; n < block.size(); ++n) {
            std::int16_t iq[2];
            std::memcpy(iq, payload.data() + n * sizeof iq, sizeof iq);
            block[n] = {static_cast<float>(iq[0]) / 32768.0f, static_cast<float>(iq[1]) / 32768.0f};
        }
        if (callback && !block.empty()) callback(block);
    }, error);
}

void Receiver::Stop() { _impl->client.Stop(); }

void Receiver::SetFrequencyHz(std::uint32_t hz) { _impl->client.Send("freq " + std::to_string(hz)); }

void Receiver::SetAttenuationDb(int db) { _impl->client.Send("atten " + std::to_string(db)); }

void Receiver::SetWideView(bool on) { _impl->client.Send(on ? "wide 1" : "wide 0"); }

void Receiver::OnWideSpectrum(WideCallback callback) {
    _impl->client.OnWide([callback = std::move(callback)](const std::vector<char>& payload) {
        double where[2];
        if (payload.size() <= sizeof where || !callback) return;
        std::memcpy(where, payload.data(), sizeof where);
        std::vector<float> db((payload.size() - sizeof where) / sizeof(float));
        std::memcpy(db.data(), payload.data() + sizeof where, db.size() * sizeof(float));
        callback(where[0], where[1], db);
    });
}

void Receiver::OnOverloadChanged(std::function<void(bool)> callback) { _impl->client.OnOverloadChanged(std::move(callback)); }

} // namespace hl2::sdrplay
