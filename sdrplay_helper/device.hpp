// SPDX-License-Identifier: MIT
// One SDRplay RSP (RSP1, RSP1A, RSP1B, RSP2), receive only, through SDRplay's own API.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace t1sdrplay {

constexpr int kNarrowRateHz = 192000;   // the RSP samples at 16 x this; the API divides by 4 and this program by 4 more
/// In the narrow mode the RSP is tuned this far to one side of the wanted frequency, so the spike every zero-IF receiver has at its
/// own centre stays out of the 192 kHz that is passed on.
constexpr std::uint32_t kOffsetHz = 150000;

struct Api;   // the API's functions (api.hpp); tests put their own in

struct Settings {
    int gainReductionDb = 40;   // 20..59
    int lnaState = 3;           // 0 = most gain; the highest usable number depends on the model and frequency
    int antenna = 0;            // RSP2 only: 0 = antenna A, 1 = antenna B, 2 = Hi-Z
    bool biasTee = false;       // power on the antenna socket
    int ppm = 0;                // frequency correction
    bool fmNotch = false;       // the RSP's own filter against FM broadcast stations
    bool dabNotch = false;      // the same against DAB
    bool wideband = false;      // 2.048 MS/s, 1.536 MHz wide (for DAB) instead of 192 kHz
    bool adsb = false;          // 2.0 MS/s, 1.536 MHz wide (for aircraft on 1090 MHz)
};

/// The LNA state the RSP accepts: `wanted` held to what this model (`hardwareVersion`) has at this frequency.
[[nodiscard]] int UsableLnaState(int hardwareVersion, double hz, int wanted);

/// Whether each of the RSP's filters goes on when listening to `hz`: never over the band being listened to.
struct Notches {
    bool fm = false;
    bool dab = false;
};
[[nodiscard]] Notches NotchesAt(const Settings& settings, double hz);

class Device {
public:
    /// Interleaved I, Q.
    using Callback = std::function<void(const std::vector<std::int16_t>&)>;

    /// `api` null: the installed SDRplay API is loaded.
    explicit Device(Settings settings, const Api* api = nullptr);
    ~Device();
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    [[nodiscard]] bool Open(std::string* error);
    [[nodiscard]] bool Start(Callback callback, std::string* error);
    void Stop();
    void SetFrequencyHz(std::uint32_t hz);
    void SetAttenuationDb(int db);   // added to the configured gain reduction
    /// The wide view (wide.hpp): narrow mode only. Set the callback before Start; SetWideView restarts the stream, so there is a
    /// short gap in the samples.
    using WideCallback = std::function<void(double centreHz, double spanHz, const std::vector<float>& db)>;
    void OnWideSpectrum(WideCallback callback);
    void SetWideView(bool on);
    /// Set before Start; called from the API's thread.
    void OnOverloadChanged(std::function<void(bool)> callback);

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace t1sdrplay
