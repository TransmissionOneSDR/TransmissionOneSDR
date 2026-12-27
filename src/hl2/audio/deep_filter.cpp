// DeepFilterNet3 through its LADSPA plugin (third_party/deepfilter/README.md), loaded when first asked for.
#include "hl2/audio/rx_denoiser.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <timeapi.h>
#pragma comment(lib, "winmm.lib")
#else
#include <dlfcn.h>
#include <filesystem>
#endif

#include <algorithm>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace hl2::audio {

namespace {

// The LADSPA 1.1 binary interface, declared here: the plugin is its only user.
struct LadspaHint {
    int flags;
    float lower;
    float upper;
};
struct LadspaDescriptor {
    unsigned long uniqueId;
    const char* label;
    int properties;
    const char* name;
    const char* maker;
    const char* copyright;
    unsigned long portCount;
    const int* portFlags;
    const char* const* portNames;
    const LadspaHint* portHints;
    void* implementationData;
    void* (*instantiate)(const LadspaDescriptor*, unsigned long sampleRate);
    void (*connectPort)(void*, unsigned long port, float* data);
    void (*activate)(void*);
    void (*run)(void*, unsigned long samples);
    void (*runAdding)(void*, unsigned long);
    void (*setRunAddingGain)(void*, float);
    void (*deactivate)(void*);
    void (*cleanup)(void*);
};
constexpr int kPortInput = 1, kPortOutput = 2, kPortControl = 4, kPortAudio = 8;

// A control's own default, as its range hint describes it.
float DefaultValue(const LadspaHint& h) {
    const float low = h.lower, high = h.upper;
    switch (h.flags & 0x3C0) {
    case 0x040: return low;
    case 0x080: return low * 0.75f + high * 0.25f;
    case 0x0C0: return (low + high) * 0.5f;
    case 0x100: return low * 0.25f + high * 0.75f;
    case 0x140: return high;
    case 0x200: return 0.0f;
    case 0x240: return 1.0f;
    case 0x280: return 100.0f;
    case 0x2C0: return 440.0f;
    default: return (h.flags & 1) ? low : 0.0f;
    }
}

using Entry = const LadspaDescriptor* (*)(unsigned long);

// The library is never unloaded: the plugin runs a thread of its own.
Entry LoadEntry(const std::wstring& dll) {
#ifdef _WIN32
    static HMODULE module = nullptr;
    if (!module) module = LoadLibraryW(dll.c_str());
    if (!module) return nullptr;
    return reinterpret_cast<Entry>(GetProcAddress(module, "ladspa_descriptor"));
#else
    static void* module = nullptr;
    if (!module) module = dlopen(std::filesystem::path(dll).c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!module) return nullptr;
    return reinterpret_cast<Entry>(dlsym(module, "ladspa_descriptor"));
#endif
}

const LadspaDescriptor* Plugin(const std::wstring& dll) {
    const Entry entry = LoadEntry(dll);
    if (!entry) return nullptr;
    for (unsigned long i = 0;; ++i) {
        const LadspaDescriptor* d = entry(i);
        if (!d) return nullptr;
        if (d->label && std::strcmp(d->label, "deep_filter_mono") == 0) return d;
    }
}

class DeepFilter final : public FrameDenoiser {
public:
    static constexpr std::size_t kFrame = 480;   // 10 ms at 48 kHz, the model's hop

    static std::unique_ptr<DeepFilter> Make(const std::wstring& dll) {
        const LadspaDescriptor* d = Plugin(dll);
        if (!d || !d->instantiate || !d->connectPort || !d->run) return nullptr;
        auto f = std::unique_ptr<DeepFilter>(new DeepFilter(d));
        return f->Start() ? std::move(f) : nullptr;
    }

    ~DeepFilter() override {
        if (!_handle) return;
        if (_plugin->deactivate) _plugin->deactivate(_handle);
        if (_plugin->cleanup) _plugin->cleanup(_handle);
    }

    std::size_t FrameSize() const override { return kFrame; }

    void Process(const float* in, float* out) override {
        if (_late.TooMany()) {   // not run again: the plugin would close the program
            std::copy_n(in, kFrame, out);
            return;
        }
        std::copy_n(in, kFrame, _in.data());
        const auto from = std::chrono::steady_clock::now();
        _plugin->run(_handle, kFrame);
        _late.Note(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
        std::copy_n(_out.data(), kFrame, out);
    }

    bool GaveUp() const override { return _late.TooMany(); }

    // The plugin reads its controls as it runs, so writing them is enough.
    void Tune(float limitDb, float postFilter) override {
        Set("Attenuation Limit (dB)", limitDb);
        Set("Post Filter Beta", postFilter);
    }

private:
    void Set(const char* name, float value) {
        for (unsigned long port = 0; port < _plugin->portCount; ++port) {
            if ((_plugin->portFlags[port] & kPortControl) && std::strcmp(_plugin->portNames[port], name) == 0) {
                _controls[port] = std::clamp(value, _plugin->portHints[port].lower, _plugin->portHints[port].upper);
            }
        }
    }

    explicit DeepFilter(const LadspaDescriptor* plugin) : _plugin(plugin), _in(kFrame), _out(kFrame), _controls(plugin->portCount, 0.0f) {}

    bool Start() {
        _handle = _plugin->instantiate(_plugin, 48000);
        if (!_handle) return false;
        bool hasIn = false, hasOut = false;
        for (unsigned long port = 0; port < _plugin->portCount; ++port) {
            const int flags = _plugin->portFlags[port];
            if ((flags & kPortAudio) && (flags & kPortInput)) {
                _plugin->connectPort(_handle, port, _in.data());
                hasIn = true;
            } else if ((flags & kPortAudio) && (flags & kPortOutput)) {
                _plugin->connectPort(_handle, port, _out.data());
                hasOut = true;
            } else if (flags & kPortControl) {
                if (flags & kPortInput) _controls[port] = DefaultValue(_plugin->portHints[port]);
                _plugin->connectPort(_handle, port, &_controls[port]);
            }
        }
        if (!hasIn || !hasOut) return false;
        if (_plugin->activate) _plugin->activate(_handle);
        return true;
    }

    const LadspaDescriptor* _plugin;
    void* _handle = nullptr;
    std::vector<float> _in;
    std::vector<float> _out;
    std::vector<float> _controls;
    LateFrames _late;
};

// The plugin starts a thread for every instance and never stops it (its ladspa/src/lib.rs, v0.5.6), so instances are
// kept and handed out again instead of being made each time the box is ticked. Never destroyed, on purpose.
struct Idle {
    std::mutex mutex;
    std::vector<std::unique_ptr<DeepFilter>> filters;
};
Idle& IdleFilters() {
    static Idle* idle = new Idle;
    return *idle;
}

#ifdef _WIN32
// The plugin waits for its worker in 2 ms sleeps. Windows' usual timer makes each last about 15 ms, the plugin takes
// every frame for late, and at about the hundredth it closes the program (2026-12-14, the user's crashes). So the fine
// timer is asked for while it runs - also when the window is minimised or covered, where Windows 11 would drop it.
class FineTimer {
public:
    FineTimer() {
#ifdef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
        PROCESS_POWER_THROTTLING_STATE state{PROCESS_POWER_THROTTLING_CURRENT_VERSION, PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION, 0};
        SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state));
#endif
        timeBeginPeriod(1);
    }
    ~FineTimer() { timeEndPeriod(1); }
    FineTimer(const FineTimer&) = delete;
    FineTimer& operator=(const FineTimer&) = delete;
};
#else
struct FineTimer {};   // Linux sleeps are already fine-grained
#endif

class Lease final : public FrameDenoiser {
public:
    explicit Lease(std::unique_ptr<DeepFilter> filter) : _filter(std::move(filter)) {}
    ~Lease() override {
        if (_filter->GaveUp()) return;   // not handed out again
        Idle& idle = IdleFilters();
        const std::lock_guard lock(idle.mutex);
        idle.filters.push_back(std::move(_filter));
    }
    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;
    std::size_t FrameSize() const override { return _filter->FrameSize(); }
    void Process(const float* in, float* out) override { _filter->Process(in, out); }
    void Tune(float limitDb, float postFilter) override { _filter->Tune(limitDb, postFilter); }
    bool GaveUp() const override { return _filter->GaveUp(); }

private:
    [[maybe_unused]] FineTimer _timer;
    std::unique_ptr<DeepFilter> _filter;
};

} // namespace

std::unique_ptr<FrameDenoiser> MakeDeepFilterDenoiser(const std::wstring& dllPath) {
    {
        Idle& idle = IdleFilters();
        const std::lock_guard lock(idle.mutex);
        if (!idle.filters.empty()) {
            auto filter = std::move(idle.filters.back());
            idle.filters.pop_back();
            return std::make_unique<Lease>(std::move(filter));
        }
    }
    auto filter = DeepFilter::Make(dllPath);
    if (!filter) return nullptr;
    return std::make_unique<Lease>(std::move(filter));
}

} // namespace hl2::audio
