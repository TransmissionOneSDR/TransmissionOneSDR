#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "hl2/rx888/ddc.hpp"
#include "hl2/rx888/usb_device.hpp"

// The RX-888 as a running receiver (2026-12-22): Pipeline turns raw ADC samples into 192 kHz I/Q for up to two receivers on its own
// thread, Receiver puts the USB device in front of it. NOT yet tried against a real RX-888.
namespace hl2::rx888 {

class Pipeline {
public:
    using Batch = std::vector<std::vector<hl2::protocol2::IqSampleF>>;   // one vector per receiver, equal lengths
    using Callback = std::function<void(const Batch&)>;

    explicit Pipeline(int adcRateHz);
    ~Pipeline();
    Pipeline(const Pipeline&) = delete;
    Pipeline& operator=(const Pipeline&) = delete;

    /// False for an ADC clock the software tuner has no plan for. receiverCount is clamped to 1..2.
    [[nodiscard]] bool Start(int receiverCount, Callback callback);
    void Stop();
    /// Raw ADC samples from the USB thread. Never blocks for long: when the processing falls a quarter of a second behind, the oldest are dropped.
    void Push(std::span<const std::int16_t> samples);
    void SetFrequencyHz(int receiver, double hz);   // receiver 0 or 1; thread safe, may be called before Start
    /// True when the input came close to full scale since the last processed block that did not.
    [[nodiscard]] bool Overloaded() const { return _overloaded.load(); }
    [[nodiscard]] std::uint64_t DroppedSamples() const { return _dropped.load(); }
    /// Called from the processing thread when Overloaded() changes. Set before Start.
    void OnOverloadChanged(std::function<void(bool)> callback) { _onOverload = std::move(callback); }

    static constexpr int kOverloadPeak = 32000;

private:
    void Run();

    int _adcRateHz = 0;
    std::array<std::unique_ptr<Ddc>, 2> _ddc;
    std::array<std::atomic<double>, 2> _frequency{};
    int _count = 1;
    Callback _callback;
    std::function<void(bool)> _onOverload;
    std::mutex _mutex;
    std::condition_variable _wake;
    std::deque<std::vector<std::int16_t>> _queue;
    std::size_t _queued = 0;   // samples in _queue
    bool _stop = false;
    std::thread _thread;
    std::atomic<bool> _overloaded{false};
    std::atomic<std::uint64_t> _dropped{0};
};

class Receiver {
public:
    struct Config {
        std::uint32_t adcRateHz = kAdcClock64M;
        std::filesystem::path firmware;   // SDDC_FX3.img, only needed when the unit has no program loaded yet
        int vga = 146;                    // gain amplifier code 0..255 (about 17 dB by the amplifier's data sheet; to be checked on a unit)
    };

    explicit Receiver(Config config);
    ~Receiver();

    /// Finds the RX-888, loads its firmware if needed and checks that it answers. `error` says what to do when it fails.
    [[nodiscard]] bool Open(std::string* error);
    [[nodiscard]] bool Start(int receiverCount, Pipeline::Callback callback, std::string* error);
    void Stop();
    void SetFrequencyHz(int receiver, double hz) { _pipeline.SetFrequencyHz(receiver, hz); }
    void SetAttenuationDb(int db);   // the step attenuator, 0..31 dB
    void OnOverloadChanged(std::function<void(bool)> callback) { _pipeline.OnOverloadChanged(std::move(callback)); }
    [[nodiscard]] const DeviceInfo& Info() const { return _info; }

private:
    Config _config;
    DeviceInfo _info;
    int _attenuationDb = 0;
    bool _streaming = false;
    Pipeline _pipeline;
    UsbDevice _usb;   // declared after the pipeline: its thread pushes into it, so it must stop first
};

} // namespace hl2::rx888
