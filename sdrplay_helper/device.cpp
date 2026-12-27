// SPDX-License-Identifier: MIT
#include "device.hpp"

#include <algorithm>
#ifndef _WIN32
#include <dlfcn.h>
#endif

namespace t1sdrplay {

#ifdef _WIN32
constexpr const char* kServiceSilent = "The SDRplay service is not answering. Restart the PC, or run RestartService.bat in SDRplay's folder.";
#else
constexpr const char* kServiceSilent = "The SDRplay service is not answering. Restart it with \"sudo systemctl restart sdrplay\", or restart the computer.";
#endif

int UsableLnaState(int hardwareVersion, double hz, int wanted) {
    // Highest LNA state by model and band (SDRplay API specification, "gain reduction tables").
    int highest = 3;                                                     // RSP1
    if (hardwareVersion == 2) highest = hz >= 420e6 ? 5 : 8;             // RSP2
    else if (hardwareVersion == 255 || hardwareVersion == 6) highest = hz < 60e6 ? 6 : (hz >= 1000e6 ? 8 : 9);   // RSP1A, RSP1B
    return std::clamp(wanted, 0, highest);
}

Notches NotchesAt(const Settings& settings, double hz) {
    return {settings.fmNotch && !(hz >= 76e6 && hz <= 108e6), settings.dabNotch && !(hz >= 160e6 && hz <= 250e6)};
}

} // namespace t1sdrplay

#include <atomic>
#include <cmath>
#include <complex>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <numbers>
#include <thread>
#include <utility>

#include "api.hpp"
#include "wide.hpp"

namespace t1sdrplay {

namespace {
// The API is opened once per process: a second receiver (the DAB window while the main window is connected, or the other way round) must
// be refused before it touches it, or closing the failed one would close the API under the working one.
std::atomic<bool> gInUse{false};

constexpr int kShiftDecimation = 4;   // 768 kS/s from the API to 192 kS/s

/// Moves the wanted frequency from `offset` Hz back to 0 Hz, then low-passes (flat to +-85 kHz) and keeps every fourth sample.
class Shifter {
public:
    Shifter() {
        constexpr int kTaps = 193;
        constexpr double kRate = kNarrowRateHz * kShiftDecimation, kCutoff = 96000.0, pi = std::numbers::pi;
        _taps.resize(kTaps);
        double sum = 0.0;
        for (int n = 0; n < kTaps; ++n) {
            const double t = n - (kTaps - 1) / 2.0;
            const double sinc = t == 0.0 ? 2.0 * kCutoff / kRate : std::sin(2.0 * pi * kCutoff * t / kRate) / (pi * t);
            const double a = 2.0 * pi * n / (kTaps - 1);
            const double value = sinc * (0.42 - 0.5 * std::cos(a) + 0.08 * std::cos(2.0 * a));   // Blackman window
            _taps[static_cast<std::size_t>(n)] = static_cast<float>(value);
            sum += value;
        }
        for (float& tap : _taps) tap = static_cast<float>(tap / sum);
        Reset();
    }
    void Reset() {
        _history.assign(_taps.size() * 2, {});
        _at = 0;
        _count = 0;
        _oscillator = 1.0;
    }
    /// Interleaved I, Q in and out.
    void Process(const std::vector<std::int16_t>& in, double offset, std::vector<std::int16_t>& out) {
        const std::complex<double> turn = std::polar(1.0, -2.0 * std::numbers::pi * offset / (kNarrowRateHz * kShiftDecimation));
        const std::size_t taps = _taps.size();
        const auto limit = [](float v) { return static_cast<std::int16_t>(std::clamp(std::lround(v), -32768L, 32767L)); };
        for (std::size_t i = 0; i + 1 < in.size(); i += 2) {
            const std::complex<float> mixed(std::complex<double>(in[i], in[i + 1]) * _oscillator);
            _oscillator *= turn;
            _history[_at] = _history[_at + taps] = mixed;
            _at = (_at + 1) % taps;
            if (++_count < kShiftDecimation) continue;
            _count = 0;
            float re = 0.0f, im = 0.0f;
            const std::complex<float>* h = &_history[_at];   // oldest first; the filter is symmetric
            for (std::size_t k = 0; k < taps; ++k) {
                re += _taps[k] * h[k].real();
                im += _taps[k] * h[k].imag();
            }
            out.push_back(limit(re));
            out.push_back(limit(im));
        }
        _oscillator /= std::abs(_oscillator);
    }

private:
    std::vector<float> _taps;
    std::vector<std::complex<float>> _history;   // ring of the last taps.size() mixed samples, stored twice
    std::size_t _at = 0;
    int _count = 0;
    std::complex<double> _oscillator{1.0, 0.0};
};
}  // namespace

bool Api::Load(Api* api, std::string* error) {
    // Loaded once and kept for the life of the program.
#ifdef _WIN32
    wchar_t folder[MAX_PATH] = {};
    if (!GetEnvironmentVariableW(L"ProgramW6432", folder, MAX_PATH)) GetEnvironmentVariableW(L"ProgramFiles", folder, MAX_PATH);
    const std::wstring path = std::wstring(folder) + L"\\SDRplay\\API\\x64\\sdrplay_api.dll";
    // Loaded by its full path only, and kept for the life of the program.
    HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) {
        if (error) *error = "SDRplay's software was not found. Install the \"Hardware API\" for Windows from sdrplay.com, then connect again.";
        return false;
    }
    const auto lookUp = [module](const char* name) { return reinterpret_cast<void*>(GetProcAddress(module, name)); };
#else
    void* module = dlopen("libsdrplay_api.so.3", RTLD_NOW);
    if (!module) module = dlopen("libsdrplay_api.so", RTLD_NOW);
    if (!module) module = dlopen("/usr/local/lib/libsdrplay_api.so", RTLD_NOW);
    if (!module) {
        if (error) *error = "SDRplay's software was not found. Install the \"API\" for Linux from sdrplay.com, then connect again.";
        return false;
    }
    const auto lookUp = [module](const char* name) { return dlsym(module, name); };
#endif
    bool complete = true;
    const auto find = [&](auto& function, const char* name) {
        function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(lookUp(name));
        if (!function) complete = false;
    };
    find(api->open, "sdrplay_api_Open");
    find(api->close, "sdrplay_api_Close");
    find(api->apiVersion, "sdrplay_api_ApiVersion");
    find(api->lock, "sdrplay_api_LockDeviceApi");
    find(api->unlock, "sdrplay_api_UnlockDeviceApi");
    find(api->getDevices, "sdrplay_api_GetDevices");
    find(api->selectDevice, "sdrplay_api_SelectDevice");
    find(api->releaseDevice, "sdrplay_api_ReleaseDevice");
    find(api->errorString, "sdrplay_api_GetErrorString");
    find(api->getDeviceParams, "sdrplay_api_GetDeviceParams");
    find(api->init, "sdrplay_api_Init");
    find(api->uninit, "sdrplay_api_Uninit");
    find(api->update, "sdrplay_api_Update");
    if (!complete && error) *error = "SDRplay's installed software is too old. Install the current \"Hardware API\" from sdrplay.com.";
    return complete;
}

struct Device::Impl {
    Settings config;
    Api api;
    bool haveApi = false;
    bool opened = false;     // sdrplay_api_Open succeeded
    bool selected = false;
    bool holds = false;      // this receiver is the one using the API
    bool streaming = false;
    sdrplay_api_DeviceT device{};
    sdrplay_api_DeviceParamsT* params = nullptr;
    std::mutex control;      // parameter changes: the GUI thread and the overload event
    std::uint32_t frequency = 7100000;
    int attenuationDb = 0;

    Callback callback;
    std::function<void(bool)> onOverload;
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::vector<std::int16_t>> queue;
    bool stop = false;
    std::thread processor;
    Shifter shifter;                        // the processing thread's, narrow mode only
    std::atomic<double> offset{kOffsetHz};  // where the wanted frequency sits above the tuned one
    std::atomic<double> tuned{0.0};         // the RSP's own centre
    bool wide = false;                      // the wide view is on: set only while the stream is stopped
    WideCallback onWide;
    Halver halve1{15}, halve2{15}, halve3{31};   // 6.144 MS/s down to 768 kS/s
    WideSpectrum spectrum;

    [[nodiscard]] bool Narrow() const { return !config.wideband && !config.adsb; }
    /// The frequency to give the RSP for the wanted one (narrow mode: to one side of it, above it when there is no room below).
    double Tune() {
        if (!Narrow()) return frequency;
        const double side = frequency > 2 * kOffsetHz ? static_cast<double>(kOffsetHz) : -static_cast<double>(kOffsetHz);
        offset = side;
        tuned = frequency - side;
        return frequency - side;
    }

    void Apply(sdrplay_api_ReasonForUpdateT reason) {
        if (streaming) api.update(device.dev, device.tuner, reason, sdrplay_api_Update_Ext1_None);
    }
    // Puts the two filters as the frequency wants them; says which of them changed.
    std::pair<bool, bool> FillNotches() {
        const Notches want = NotchesAt(config, frequency);
        std::pair<bool, bool> changed{false, false};
        const auto set = [](unsigned char& field, bool on) {
            const unsigned char value = on ? 1 : 0;
            const bool differs = field != value;
            field = value;
            return differs;
        };
        if (device.hwVer == SDRPLAY_RSP1A_ID || device.hwVer == SDRPLAY_RSP1B_ID) {
            changed.first = set(params->devParams->rsp1aParams.rfNotchEnable, want.fm);
            changed.second = set(params->devParams->rsp1aParams.rfDabNotchEnable, want.dab);
        } else if (device.hwVer == SDRPLAY_RSP2_ID) {
            changed.first = set(params->rxChannelA->rsp2TunerParams.rfNotchEnable, want.fm);
        }
        return changed;
    }
    void FillGain() {
        auto& gain = params->rxChannelA->tunerParams.gain;
        gain.gRdB = std::clamp(config.gainReductionDb + attenuationDb, 20, 59);
        gain.LNAstate = static_cast<unsigned char>(UsableLnaState(device.hwVer, frequency, config.lnaState));
    }

    static void OnStream(short* xi, short* xq, sdrplay_api_StreamCbParamsT*, unsigned int count, unsigned int, void* context) {
        auto* self = static_cast<Impl*>(context);
        std::vector<std::int16_t> block(2 * static_cast<std::size_t>(count));
        for (unsigned int n = 0; n < count; ++n) {
            block[2 * n] = xi[n];
            block[2 * n + 1] = xq[n];
        }
        {
            std::lock_guard lock(self->mutex);
            self->queue.push_back(std::move(block));
            while (self->queue.size() > (self->wide ? 8192u : self->Narrow() ? 1024u : 2048u)) self->queue.pop_front();   // far behind: drop the oldest
        }
        self->wake.notify_one();
    }
    static void OnEvent(sdrplay_api_EventT event, sdrplay_api_TunerSelectT tuner, sdrplay_api_EventParamsT* data, void* context) {
        auto* self = static_cast<Impl*>(context);
        if (event != sdrplay_api_PowerOverloadChange) return;
        // The API reports no further overload until this one is acknowledged.
        self->api.update(self->device.dev, tuner, sdrplay_api_Update_Ctrl_OverloadMsgAck, sdrplay_api_Update_Ext1_None);
        if (self->onOverload) self->onOverload(data->powerOverloadParams.powerOverloadChangeType == sdrplay_api_Overload_Detected);
    }

    void Process() {
        std::vector<std::int16_t> gathered, shifted, half, quarter, eighth;
        std::vector<float> db;
        for (;;) {
            std::vector<std::int16_t> block;
            {
                std::unique_lock lock(mutex);
                wake.wait(lock, [this] { return stop || !queue.empty(); });
                if (stop) return;
                block = std::move(queue.front());
                queue.pop_front();
            }
            gathered.insert(gathered.end(), block.begin(), block.end());
            if (gathered.size() >= (wide ? 512u * kShiftDecimation * 8 : Narrow() ? 512u * kShiftDecimation : 512u) && callback) {
                if (Narrow()) {
                    shifted.clear();
                    if (wide) {
                        if (spectrum.Process(gathered, db) && onWide) onWide(tuned.load(), kWideSpanHz, db);
                        halve1.Process(gathered, half);
                        halve2.Process(half, quarter);
                        halve3.Process(quarter, eighth);
                        shifter.Process(eighth, offset.load(), shifted);
                    } else {
                        shifter.Process(gathered, offset.load(), shifted);
                    }
                    callback(shifted);
                } else {
                    callback(gathered);
                }
                gathered.clear();
            }
        }
    }

    void Close() {
        if (selected) api.releaseDevice(&device);
        if (opened) api.close();
        selected = opened = false;
        if (holds) gInUse = false;
        holds = false;
        params = nullptr;
    }
};

Device::Device(Settings config, const Api* api) : _impl(std::make_unique<Impl>()) {
    _impl->config = config;
    if (api) {
        _impl->api = *api;
        _impl->haveApi = true;
    }
}

Device::~Device() {
    Stop();
    _impl->Close();
}

bool Device::Open(std::string* error) {
    Impl& d = *_impl;
    const auto fail = [&d, error](const std::string& text) {
        if (error) *error = text;
        d.Close();
        return false;
    };
    if (!d.haveApi) {
        if (!Api::Load(&d.api, error)) return false;
        d.haveApi = true;
    }
    if (!d.holds && gInUse.exchange(true)) {
        if (error) *error = "The SDRplay receiver is already in use.";
        return false;
    }
    d.holds = true;
    if (d.api.open() != sdrplay_api_Success) return fail(kServiceSilent);
    d.opened = true;
    float version = 0.0f;
    if (d.api.apiVersion(&version) != sdrplay_api_Success || version < 3.149f || version >= 4.0f)
        return fail("This program needs SDRplay's \"Hardware API\" version 3.15 or a later 3.x one.");

    d.api.lock();
    sdrplay_api_DeviceT devices[SDRPLAY_MAX_DEVICES]{};
    unsigned int count = 0;
    std::string problem;
    if (d.api.getDevices(devices, &count, SDRPLAY_MAX_DEVICES) != sdrplay_api_Success || count == 0) {
        problem = "No SDRplay receiver was found. Plug it in, and close SDRuno, SDR++ or any other program that is using it.";
    } else {
        const int hw = devices[0].hwVer;
        if (hw != SDRPLAY_RSP1_ID && hw != SDRPLAY_RSP1A_ID && hw != SDRPLAY_RSP1B_ID && hw != SDRPLAY_RSP2_ID) {
            problem = "This SDRplay model is not supported yet (RSP1, RSP1A, RSP1B and RSP2 are).";
        } else {
            d.device = devices[0];
            d.device.tuner = sdrplay_api_Tuner_A;
            const auto result = d.api.selectDevice(&d.device);
            if (result == sdrplay_api_Success) d.selected = true;
            else problem = std::string("The SDRplay receiver could not be opened: ") + d.api.errorString(result);
        }
    }
    d.api.unlock();
    if (!problem.empty()) return fail(problem);
    if (d.api.getDeviceParams(d.device.dev, &d.params) != sdrplay_api_Success || !d.params || !d.params->rxChannelA || !d.params->devParams)
        return fail("The SDRplay receiver did not give its settings.");
    return true;
}

bool Device::Start(Callback callback, std::string* error) {
    Stop();
    Impl& d = *_impl;
    if (!d.selected || !d.params) {
        if (error) *error = "The SDRplay receiver is not open";
        return false;
    }
    {
        std::lock_guard lock(d.control);
        // 3.072 MS/s from the converter, zero IF, divided by 4 in the API: 768 kS/s, which the Shifter turns into 192 kS/s.
        d.params->devParams->fsFreq.fsHz = d.config.adsb ? 2000000.0 : d.config.wideband ? 2048000.0 : d.wide ? kWideRateHz : kNarrowRateHz * 16.0;
        d.params->devParams->ppm = d.config.ppm;
        auto& channel = *d.params->rxChannelA;
        channel.tunerParams.ifType = sdrplay_api_IF_Zero;
        channel.tunerParams.bwType = d.config.wideband || d.config.adsb ? sdrplay_api_BW_1_536 : d.wide ? sdrplay_api_BW_5_000 : sdrplay_api_BW_0_600;
        channel.tunerParams.rfFreq.rfHz = d.Tune();
        channel.ctrlParams.decimation.enable = d.config.wideband || d.config.adsb || d.wide ? 0 : 1;
        channel.ctrlParams.decimation.decimationFactor = d.config.wideband || d.config.adsb || d.wide ? 1 : 4;
        channel.ctrlParams.decimation.wideBandSignal = 1;
        channel.ctrlParams.agc.enable = sdrplay_api_AGC_DISABLE;   // the app's gain control and AGC do this
        d.FillGain();
        d.FillNotches();
        if (d.device.hwVer == SDRPLAY_RSP2_ID) {
            auto& rsp2 = channel.rsp2TunerParams;
            rsp2.biasTEnable = d.config.biasTee ? 1 : 0;
            rsp2.amPortSel = d.config.antenna == 2 ? sdrplay_api_Rsp2_AMPORT_1 : sdrplay_api_Rsp2_AMPORT_2;
            rsp2.antennaSel = d.config.antenna == 1 ? sdrplay_api_Rsp2_ANTENNA_B : sdrplay_api_Rsp2_ANTENNA_A;
        } else if (d.device.hwVer != SDRPLAY_RSP1_ID) {
            channel.rsp1aTunerParams.biasTEnable = d.config.biasTee ? 1 : 0;
        }
    }
    d.callback = std::move(callback);
    d.stop = false;
    d.queue.clear();
    d.shifter.Reset();
    d.halve1.Reset();
    d.halve2.Reset();
    d.halve3.Reset();
    d.spectrum.Reset();
    d.processor = std::thread([&d] { d.Process(); });
    sdrplay_api_CallbackFnsT functions{};
    functions.StreamACbFn = &Impl::OnStream;
    functions.EventCbFn = &Impl::OnEvent;
    const auto result = d.api.init(d.device.dev, &functions, &d);
    if (result != sdrplay_api_Success) {
        if (error) *error = std::string("The SDRplay receiver did not start: ") + d.api.errorString(result);
        Stop();
        return false;
    }
    d.streaming = true;
    return true;
}

void Device::Stop() {
    Impl& d = *_impl;
    if (d.streaming) {
        d.streaming = false;
        d.api.uninit(d.device.dev);   // no more callbacks after this returns
    }
    {
        std::lock_guard lock(d.mutex);
        d.stop = true;
    }
    d.wake.notify_all();
    if (d.processor.joinable()) d.processor.join();
}

void Device::SetFrequencyHz(std::uint32_t hz) {
    Impl& d = *_impl;
    std::lock_guard lock(d.control);
    d.frequency = hz;
    if (!d.params) return;
    d.params->rxChannelA->tunerParams.rfFreq.rfHz = d.Tune();
    const auto before = d.params->rxChannelA->tunerParams.gain.LNAstate;
    d.FillGain();
    // Gain first when the band change makes the old LNA state invalid.
    if (before != d.params->rxChannelA->tunerParams.gain.LNAstate) d.Apply(sdrplay_api_Update_Tuner_Gr);
    d.Apply(sdrplay_api_Update_Tuner_Frf);
    const auto [fm, dab] = d.FillNotches();
    const bool rsp2 = d.device.hwVer == SDRPLAY_RSP2_ID;
    if (fm) d.Apply(rsp2 ? sdrplay_api_Update_Rsp2_RfNotchControl : sdrplay_api_Update_Rsp1a_RfNotchControl);
    if (dab) d.Apply(sdrplay_api_Update_Rsp1a_RfDabNotchControl);
}

void Device::SetAttenuationDb(int db) {
    Impl& d = *_impl;
    std::lock_guard lock(d.control);
    d.attenuationDb = std::max(0, db);
    if (!d.params) return;
    d.FillGain();
    d.Apply(sdrplay_api_Update_Tuner_Gr);
}

void Device::OnWideSpectrum(WideCallback callback) { _impl->onWide = std::move(callback); }

void Device::SetWideView(bool on) {
    Impl& d = *_impl;
    if (!d.Narrow() || d.wide == on) return;
    if (!d.streaming) {
        d.wide = on;
        return;
    }
    // The sample rate cannot change under a running stream.
    const Callback callback = d.callback;
    Stop();
    d.wide = on;
    std::string error;
    if (!Start(callback, &error) && on) {   // no wide view then: keep the listening
        d.wide = false;
        (void)Start(callback, &error);
    }
}

void Device::OnOverloadChanged(std::function<void(bool)> callback) { _impl->onOverload = std::move(callback); }

} // namespace t1sdrplay

