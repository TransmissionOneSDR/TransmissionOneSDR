#include "hl2/rx888/receiver.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>

namespace hl2::rx888 {

Pipeline::Pipeline(int adcRateHz) : _adcRateHz(adcRateHz) {}

Pipeline::~Pipeline() { Stop(); }

bool Pipeline::Start(int receiverCount, Callback callback) {
    Stop();
    const auto plan = MakeDdcPlan(_adcRateHz);
    if (!plan) return false;
    _count = std::clamp(receiverCount, 1, 2);
    for (int r = 0; r < 2; ++r) _ddc[static_cast<size_t>(r)] = r < _count ? std::make_unique<Ddc>(*plan) : nullptr;
    _callback = std::move(callback);
    _queue.clear();
    _queued = 0;
    _stop = false;
    _dropped = 0;
    _overloaded = false;
    _thread = std::thread([this] { Run(); });
    return true;
}

void Pipeline::Stop() {
    {
        std::lock_guard lock(_mutex);
        _stop = true;
    }
    _wake.notify_all();
    if (_thread.joinable()) _thread.join();
}

void Pipeline::Push(std::span<const std::int16_t> samples) {
    {
        std::lock_guard lock(_mutex);
        _queue.emplace_back(samples.begin(), samples.end());
        _queued += samples.size();
        const auto limit = static_cast<std::size_t>(_adcRateHz / 4);
        while (_queued > limit && _queue.size() > 1) {
            _queued -= _queue.front().size();
            _dropped += _queue.front().size();
            _queue.pop_front();
        }
    }
    _wake.notify_one();
}

void Pipeline::SetFrequencyHz(int receiver, double hz) {
    if (receiver >= 0 && receiver < 2) _frequency[static_cast<size_t>(receiver)].store(hz);
}

void Pipeline::Run() {
    Batch batch(static_cast<size_t>(_count));
    for (;;) {
        std::vector<std::int16_t> block;
        {
            std::unique_lock lock(_mutex);
            _wake.wait(lock, [this] { return _stop || !_queue.empty(); });
            if (_stop) return;
            block = std::move(_queue.front());
            _queue.pop_front();
            _queued -= block.size();
        }
        int peak = 0;
        for (int r = 0; r < _count; ++r) {
            Ddc& ddc = *_ddc[static_cast<size_t>(r)];
            ddc.SetTuneHz(_frequency[static_cast<size_t>(r)].load());
            batch[static_cast<size_t>(r)].clear();
            ddc.Process(block, batch[static_cast<size_t>(r)]);
            peak = std::max(peak, ddc.TakePeak());
        }
        const bool overloaded = peak >= kOverloadPeak;
        if (overloaded != _overloaded.exchange(overloaded) && _onOverload) _onOverload(overloaded);
        if (!batch[0].empty() && _callback) _callback(batch);
    }
}

Receiver::Receiver(Config config) : _config(std::move(config)), _pipeline(static_cast<int>(_config.adcRateHz)) {}

Receiver::~Receiver() { Stop(); }

bool Receiver::Open(std::string* error) {
    const auto fail = [error](const std::string& text) {
        if (error) *error = text;
        return false;
    };
    auto devices = UsbDevice::Enumerate();
    if (devices.empty())
#ifdef _WIN32
        return fail("No RX-888 was found. Plug it into a USB 3 port; Windows must use the WinUSB driver for it (the free tool Zadig sets this).");
#else
        return fail("No RX-888 was found. Plug it into a USB 3 port.");
#endif
    if (devices.front().productId == kBootloaderProductId) {
        std::ifstream file(_config.firmware, std::ios::binary);
        if (_config.firmware.empty() || !file)
            return fail("The RX-888 needs its firmware file SDDC_FX3.img. Choose it in Settings > Radio Options > RX-888 firmware.");
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        const auto image = ParseFx3Image(bytes, error);
        if (!image) return false;
        if (!_usb.Open(devices.front(), error) || !_usb.UploadFirmware(*image, error)) return false;
        _usb.Close();
        // The chip restarts and appears again with the running id.
        devices.clear();
        for (int i = 0; i < 50 && (devices.empty() || devices.front().productId != kRunningProductId); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            devices = UsbDevice::Enumerate();
        }
        if (devices.empty() || devices.front().productId != kRunningProductId)
#ifdef _WIN32
            return fail("The firmware was sent but the RX-888 did not come back. It may need the WinUSB driver (Zadig) a second time, "
                        "for the device that has now appeared.");
#else
            return fail("The firmware was sent but the RX-888 did not come back. Unplug it, plug it in again and press Connect.");
#endif
    }
    if (!_usb.Open(devices.front(), error)) return false;
    std::vector<std::uint8_t> reply;
    if (!_usb.Control(TestDevice(), &reply, error)) return false;
    if (const auto info = ParseTestDevice(reply)) _info = *info;
    return true;
}

bool Receiver::Start(int receiverCount, Pipeline::Callback callback, std::string* error) {
    Stop();
    if (!_usb.IsOpen()) {
        if (error) *error = "The RX-888 is not open";
        return false;
    }
    if (!_pipeline.Start(receiverCount, std::move(callback))) {
        if (error) *error = "The RX-888 sample clock is not supported";
        return false;
    }
    const bool ok = _usb.Control(SetAdcClock(_config.adcRateHz), nullptr, error) && _usb.Control(SetAttenuator(_attenuationDb * 2), nullptr, error) &&
                    _usb.Control(SetVga(_config.vga), nullptr, error) &&
                    _usb.StartStreaming([this](std::span<const std::int16_t> s) { _pipeline.Push(s); }, error) &&
                    _usb.Control(StartStream(), nullptr, error);
    _streaming = ok;
    if (!ok) {
        _usb.StopStreaming();
        _pipeline.Stop();
    }
    return ok;
}

void Receiver::Stop() {
    if (_streaming) {
        std::string ignored;
        (void)_usb.Control(StopStream(), nullptr, &ignored);
        _streaming = false;
    }
    _usb.StopStreaming();
    _pipeline.Stop();
}

void Receiver::SetAttenuationDb(int db) {
    _attenuationDb = std::clamp(db, 0, 31);
    if (!_usb.IsOpen()) return;
    std::string ignored;
    (void)_usb.Control(SetAttenuator(_attenuationDb * 2), nullptr, &ignored);
}

} // namespace hl2::rx888
