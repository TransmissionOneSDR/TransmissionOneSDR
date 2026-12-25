#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF

// SDRplay RSP receivers, receive only, through the separate helper program t1-sdrplay-helper (sdrplay_helper/, MIT licence). This
// program holds no SDRplay code: it starts the helper and talks to it over its standard input and output. The helper is an optional
// part of the installer, and needs SDRplay's "Hardware API" installed from sdrplay.com.
namespace hl2::sdrplay {

constexpr int kOutputRateHz = 192000;

struct Config {
    int gainReductionDb = 40;   // 20..59, with the app's gain control fully up
    int lnaState = 3;           // 0 = most gain; the highest usable number depends on the model and frequency
    int antenna = 0;            // RSP2 only: 0 = antenna A, 1 = antenna B, 2 = Hi-Z
    bool biasTee = false;       // power on the antenna socket
    int ppm = 0;                // frequency correction
    bool fmNotch = false;       // the RSP's own filter against strong FM broadcast stations (not the RSP1)
    bool dabNotch = false;      // the same against DAB (RSP1A and RSP1B only)
    bool wideband = false;      // 2.048 MS/s, 1.536 MHz wide (for DAB) instead of 192 kHz
    bool adsb = false;          // 2.0 MS/s, 1.536 MHz wide (for aircraft on 1090 MHz)
};

class Receiver {
public:
    using Callback = std::function<void(const std::vector<hl2::protocol2::IqSampleF>&)>;

    /// `helperPath` empty: sdrplay\t1-sdrplay-helper.exe in the program's own folder.
    explicit Receiver(Config config, std::wstring helperPath = {});
    ~Receiver();
    Receiver(const Receiver&) = delete;
    Receiver& operator=(const Receiver&) = delete;

    [[nodiscard]] bool Open(std::string* error);
    [[nodiscard]] bool Start(Callback callback, std::string* error);
    void Stop();   // no more callbacks once this returns
    void SetFrequencyHz(std::uint32_t hz);
    void SetAttenuationDb(int db);   // added to the configured gain reduction
    /// The wide view: 5 MHz of spectrum around where the RSP is tuned, while listening goes on (narrow mode only). The callback gets
    /// dB below full scale, lowest frequency first, about 15 times a second, from the reading thread. Set it before Start.
    using WideCallback = std::function<void(double centreHz, double spanHz, const std::vector<float>& db)>;
    void OnWideSpectrum(WideCallback callback);
    void SetWideView(bool on);
    /// Set before Start; called from the reading thread.
    void OnOverloadChanged(std::function<void(bool)> callback);

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace hl2::sdrplay
