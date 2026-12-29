#include "hl2/rtlsdr/receiver.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <numbers>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "hl2/rx888/ddc.hpp"   // DesignLowPass

namespace hl2::rtlsdr {

bool Api::Load(const std::filesystem::path& dll, Api* api, std::string* error) {
    // The library stays loaded for the life of the program.
#ifdef _WIN32
    HMODULE module = dll.empty() ? LoadLibraryExW(L"rtlsdr.dll", nullptr, LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32) : LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) {
        if (error) *error = "The RTL-SDR library rtlsdr.dll could not be loaded (Windows error " + std::to_string(GetLastError()) +
                            "). Choose it in Settings > Radio Options > RTL-SDR library.";
        return false;
    }
    const auto lookUp = [module](const char* name) { return reinterpret_cast<void*>(GetProcAddress(module, name)); };
#else
    void* module = dll.empty() ? dlopen("librtlsdr.so.2", RTLD_NOW) : dlopen(dll.c_str(), RTLD_NOW);
    if (!module && dll.empty()) module = dlopen("librtlsdr.so.0", RTLD_NOW);
    if (!module) {
        const char* why = dlerror();
        if (error) *error = std::string("The RTL-SDR library could not be loaded. Install it with \"sudo apt install librtlsdr0\". (") +
                            (why ? why : "no reason given") + ")";
        return false;
    }
    const auto lookUp = [module](const char* name) { return dlsym(module, name); };
#endif
    bool complete = true;
    const auto find = [&](auto& function, const char* name, bool required = true) {
        function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(lookUp(name));
        if (!function && required) complete = false;
    };
    find(api->getDeviceCount, "rtlsdr_get_device_count");
    find(api->open, "rtlsdr_open");
    find(api->close, "rtlsdr_close");
    find(api->setSampleRate, "rtlsdr_set_sample_rate");
    find(api->setCenterFreq, "rtlsdr_set_center_freq");
    find(api->setFreqCorrection, "rtlsdr_set_freq_correction");
    find(api->setTunerGainMode, "rtlsdr_set_tuner_gain_mode");
    find(api->getTunerGains, "rtlsdr_get_tuner_gains");
    find(api->setTunerGain, "rtlsdr_set_tuner_gain");
    find(api->setBiasTee, "rtlsdr_set_bias_tee", false);
    find(api->resetBuffer, "rtlsdr_reset_buffer");
    find(api->readAsync, "rtlsdr_read_async");
    find(api->cancelAsync, "rtlsdr_cancel_async");
    if (!complete && error) *error = "That file is not a usable RTL-SDR library (functions are missing).";
    return complete;
}

Downconverter::Downconverter() {
    _taps = hl2::rx888::DesignLowPass(kSampleRateHz, 85000.0, 192000.0 - 85000.0, 80.0);
    _history.assign(_taps.size() * 2, {});
}

void Downconverter::Process(std::span<const std::uint8_t> in, std::vector<hl2::protocol2::IqSampleF>& out) {
    const std::size_t n = _taps.size();
    const double step = -2.0 * std::numbers::pi * _offsetHz.load() / kSampleRateHz;
    std::complex<double> osc = std::polar(1.0, _phase);
    const std::complex<double> turn = std::polar(1.0, step);
    std::size_t clipped = 0;
    for (std::size_t i = 0; i + 1 < in.size(); i += 2) {
        clipped += (in[i] == 0 || in[i] == 255 || in[i + 1] == 0 || in[i + 1] == 255) ? 1 : 0;
        const std::complex<double> x((in[i] - 127.4) / 128.0, (in[i + 1] - 127.4) / 128.0);
        const std::complex<float> mixed(x * osc);
        osc *= turn;
        _history[_at] = _history[_at + n] = mixed;
        _at = (_at + 1) % n;
        if (++_phaseCount < kDecimation) continue;
        _phaseCount = 0;
        float re = 0.0f, im = 0.0f;
        const std::complex<float>* h = &_history[_at];   // oldest first; the filter is symmetric
        for (std::size_t k = 0; k < n; ++k) {
            re += _taps[k] * h[k].real();
            im += _taps[k] * h[k].imag();
        }
        out.push_back({re, im});
    }
    _phase = std::remainder(_phase + step * static_cast<double>(in.size() / 2), 2.0 * std::numbers::pi);
    _overloaded = clipped * 1000 > in.size() / 2;
}

int NearestGain(std::span<const int> gains, int wanted) {
    if (gains.empty()) return wanted;
    return *std::min_element(gains.begin(), gains.end(), [wanted](int a, int b) { return std::abs(a - wanted) < std::abs(b - wanted); });
}

Receiver::~Receiver() {
    Stop();
    if (_device) _api.close(_device);
}

bool Receiver::Open(std::string* error) {
    const auto fail = [this, error](const char* text) {
        if (error) *error = text;
        if (_device) _api.close(_device);
        _device = nullptr;
        return false;
    };
#ifdef _WIN32
    if (_api.getDeviceCount() == 0) return fail("No RTL-SDR dongle was found. Plug it in; your user also needs permission to use it (the librtlsdr0 package sets this up).");
    if (_api.open(&_device, 0) != 0) {
        _device = nullptr;
        return fail("The RTL-SDR could not be opened. Is another program using it, or the kernel's TV driver (dvb_usb_rtl28xxu)?");
    }
#else
    if (_api.getDeviceCount() == 0) return fail("No RTL-SDR dongle was found. Plug it in.");
    if (_api.open(&_device, 0) != 0) {
        _device = nullptr;
        return fail("The RTL-SDR could not be opened. Is another program using it? If not, unplug it and plug it in again.");
    }
#endif
    if (_api.setSampleRate(_device, kSampleRateHz) != 0) return fail("The RTL-SDR did not accept the sample rate.");
    if (_config.ppm != 0) _api.setFreqCorrection(_device, _config.ppm);
    _api.setTunerGainMode(_device, 1);
    if (const int count = _api.getTunerGains(_device, nullptr); count > 0) {
        _gains.resize(static_cast<std::size_t>(count));
        _api.getTunerGains(_device, _gains.data());
    }
    ApplyGain();
    if (_api.setBiasTee) _api.setBiasTee(_device, _config.biasTee ? 1 : 0);
    SetFrequencyHz(_frequency);
    return true;
}

void Receiver::SetFrequencyHz(std::uint32_t hz) {
    _frequency = hz;
    const std::uint32_t centre = hz > kOffsetHz ? hz - kOffsetHz : hz;
    _down.SetOffsetHz(static_cast<double>(hz - centre));
    if (_device) _api.setCenterFreq(_device, centre);
}

void Receiver::SetAttenuationDb(int db) {
    _attenuationDb = std::max(0, db);
    ApplyGain();
}

void Receiver::ApplyGain() {
    if (_device) _api.setTunerGain(_device, NearestGain(_gains, _config.gainTenthDb - _attenuationDb * 10));
}

bool Receiver::Start(Callback callback, std::string* error) {
    Stop();
    if (!_device) {
        if (error) *error = "The RTL-SDR is not open";
        return false;
    }
    _callback = std::move(callback);
    _stop = false;
    _queue.clear();
    _api.resetBuffer(_device);
    _processor = std::thread([this] { Process(); });
    _reading = true;
    _reader = std::thread([this] {
        _api.readAsync(_device, &Receiver::OnRead, this, 15, 16384);   // returns after cancelAsync, or when the dongle is unplugged
        _reading = false;
    });
    return true;
}

void Receiver::Stop() {
    if (_reader.joinable()) {
        // A cancel that arrives before the read has really begun is ignored, so repeat it until the read returns.
        while (_reading.load()) {
            _api.cancelAsync(_device);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        _reader.join();
    }
    {
        std::lock_guard lock(_mutex);
        _stop = true;
    }
    _wake.notify_all();
    if (_processor.joinable()) _processor.join();
}

void Receiver::OnRead(unsigned char* data, std::uint32_t length, void* context) {
    auto* self = static_cast<Receiver*>(context);
    {
        std::lock_guard lock(self->_mutex);
        self->_queue.emplace_back(data, data + length);
        while (self->_queue.size() > 48) self->_queue.pop_front();   // about a quarter of a second behind: drop the oldest
    }
    self->_wake.notify_one();
}

void Receiver::Process() {
    std::vector<hl2::protocol2::IqSampleF> out;
    bool overloaded = false;
    for (;;) {
        std::vector<std::uint8_t> block;
        {
            std::unique_lock lock(_mutex);
            _wake.wait(lock, [this] { return _stop || !_queue.empty(); });
            if (_stop) return;
            block = std::move(_queue.front());
            _queue.pop_front();
        }
        out.clear();
        _down.Process(block, out);
        if (_down.Overloaded() != overloaded) {
            overloaded = _down.Overloaded();
            if (_onOverload) _onOverload(overloaded);
        }
        if (!out.empty() && _callback) _callback(out);
    }
}

} // namespace hl2::rtlsdr
