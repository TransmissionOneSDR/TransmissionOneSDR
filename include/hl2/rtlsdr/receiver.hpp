#pragma once

#include <atomic>
#include <complex>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF

// RTL-SDR dongles (2026-12-22), receive only, through librtlsdr's rtlsdr.dll loaded when connecting (nothing is linked in, so the app
// runs without it). Written for the RTL-SDR Blog build (github.com/rtlsdrblog/rtl-sdr-blog), which handles HF on the V3 and V4 itself.
// NOT yet tried against a real dongle.
namespace hl2::rtlsdr {

constexpr int kSampleRateHz = 1536000;   // 8 x the app's 192 kHz
constexpr int kDecimation = 8;
/// The dongle is tuned this far below the wanted frequency, so its spike at the centre stays out of the received band.
constexpr std::uint32_t kOffsetHz = 300000;

/// The few librtlsdr functions used (see rtl-sdr.h). Tests put their own in.
struct Api {
    std::uint32_t (*getDeviceCount)() = nullptr;
    int (*open)(void** dev, std::uint32_t index) = nullptr;
    int (*close)(void* dev) = nullptr;
    int (*setSampleRate)(void* dev, std::uint32_t rate) = nullptr;
    int (*setCenterFreq)(void* dev, std::uint32_t hz) = nullptr;
    int (*setFreqCorrection)(void* dev, int ppm) = nullptr;
    int (*setTunerGainMode)(void* dev, int manual) = nullptr;
    int (*getTunerGains)(void* dev, int* gains) = nullptr;   // tenths of a dB; null pointer returns the count
    int (*setTunerGain)(void* dev, int gain) = nullptr;
    int (*setBiasTee)(void* dev, int on) = nullptr;   // optional (not in every build)
    int (*resetBuffer)(void* dev) = nullptr;
    int (*readAsync)(void* dev, void (*callback)(unsigned char*, std::uint32_t, void*), void* context, std::uint32_t count, std::uint32_t bytes) = nullptr;
    int (*cancelAsync)(void* dev) = nullptr;

    /// Loads `dll` (empty: "rtlsdr.dll" beside the program). False with a message when it cannot be used.
    [[nodiscard]] static bool Load(const std::filesystem::path& dll, Api* api, std::string* error);
};

/// Raw 8-bit I/Q pairs at 1.536 MS/s to 192 kHz I/Q: the signal `offsetHz` above the dongle's centre moves to 0 Hz, then a low-pass
/// (flat to +-85 kHz) and every eighth sample.
class Downconverter {
public:
    Downconverter();
    void SetOffsetHz(double hz) { _offsetHz.store(hz); }   // thread safe
    void Process(std::span<const std::uint8_t> in, std::vector<hl2::protocol2::IqSampleF>& out);
    /// True when the last Process() call saw more than 1 sample in 1000 at the end of the converter's range.
    [[nodiscard]] bool Overloaded() const { return _overloaded; }

private:
    std::vector<float> _taps;
    std::vector<std::complex<float>> _history;   // ring of the last taps.size() mixed samples, stored twice
    std::size_t _at = 0;
    int _phaseCount = 0;
    double _phase = 0.0;   // radians
    std::atomic<double> _offsetHz{0.0};
    bool _overloaded = false;
};

/// The gain (tenths of a dB) of `gains` closest to `wanted`; `wanted` itself when the list is empty.
[[nodiscard]] int NearestGain(std::span<const int> gains, int wanted);

class Receiver {
public:
    using Callback = std::function<void(const std::vector<hl2::protocol2::IqSampleF>&)>;
    struct Config {
        int gainTenthDb = 297;   // tuner gain with the app's gain control fully up
        int ppm = 0;             // frequency correction
        bool biasTee = false;    // power on the antenna socket
    };

    Receiver(Api api, Config config) : _api(api), _config(config) {}
    ~Receiver();
    Receiver(const Receiver&) = delete;
    Receiver& operator=(const Receiver&) = delete;

    [[nodiscard]] bool Open(std::string* error);
    [[nodiscard]] bool Start(Callback callback, std::string* error);
    void Stop();
    void SetFrequencyHz(std::uint32_t hz);
    void SetAttenuationDb(int db);   // taken off the configured tuner gain
    /// Called from the processing thread when the overload state changes. Set before Start.
    void OnOverloadChanged(std::function<void(bool)> callback) { _onOverload = std::move(callback); }

private:
    static void OnRead(unsigned char* data, std::uint32_t length, void* context);
    void ApplyGain();
    void Process();

    Api _api;
    Config _config;
    void* _device = nullptr;
    std::vector<int> _gains;
    int _attenuationDb = 0;
    std::uint32_t _frequency = 7100000;
    Downconverter _down;
    Callback _callback;
    std::function<void(bool)> _onOverload;
    std::mutex _mutex;
    std::condition_variable _wake;
    std::deque<std::vector<std::uint8_t>> _queue;
    bool _stop = false;
    std::atomic<bool> _reading{false};
    std::thread _reader;
    std::thread _processor;
};

} // namespace hl2::rtlsdr
