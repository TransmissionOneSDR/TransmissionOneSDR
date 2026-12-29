#include "hl2/dab/dab_receiver.hpp"

#ifndef HL2_HAVE_DAB

namespace hl2::dab {
struct Receiver::Impl {};
Receiver::Receiver() = default;
Receiver::~Receiver() = default;
bool Receiver::Available() { return false; }
bool Receiver::Start(Audio) { return false; }
void Receiver::Stop() {}
void Receiver::Push(std::span<const hl2::protocol2::IqSampleF>) {}
bool Receiver::Select(const std::string&) { return false; }
Status Receiver::Snapshot() const { return {}; }
} // namespace hl2::dab

#else

#include <algorithm>
#include <complex>
#include <deque>
#include <mutex>

#include "dab-api.h"

namespace hl2::dab {

namespace {

// The library pulls its samples from a "device": this one hands out what Push() has queued.
class QueueDevice final : public deviceHandler {
public:
    bool restartReader(int32_t) override { return true; }
    void stopReader() override {}
    void resetBuffer() override {
        std::lock_guard lock(mutex);
        queue.clear();
    }
    int32_t Samples() override {
        std::lock_guard lock(mutex);
        return static_cast<int32_t>(queue.size());
    }
    int32_t getSamples(std::complex<float>* out, int32_t wanted) override {
        std::lock_guard lock(mutex);
        const auto n = static_cast<int32_t>(std::min<std::size_t>(queue.size(), static_cast<std::size_t>(wanted)));
        std::copy_n(queue.begin(), n, out);
        queue.erase(queue.begin(), queue.begin() + n);
        return n;
    }
    std::mutex mutex;
    std::deque<std::complex<float>> queue;
};

} // namespace

struct Receiver::Impl {
    QueueDevice device;
    void* handle = nullptr;
    API_struct callbacks{};
    Audio audio;
    mutable std::mutex mutex;
    Status status;

    static Impl& From(void* context) { return *static_cast<Impl*>(context); }
};

Receiver::Receiver() : _impl(std::make_unique<Impl>()) {}

Receiver::~Receiver() { Stop(); }

bool Receiver::Available() { return true; }

bool Receiver::Start(Audio audio) {
    Stop();
    Impl& d = *_impl;
    d.audio = std::move(audio);
    d.status = {};
    d.device.resetBuffer();
    API_struct& c = d.callbacks;
    c.dabMode = 1;
    c.thresholdValue = 3;
    c.syncsignal_Handler = [](bool synced, void* ctx) {
        Impl& s = Impl::From(ctx);
        std::lock_guard lock(s.mutex);
        s.status.synced = synced;
    };
    c.systemdata_Handler = [](bool synced, int16_t snr, int32_t, void* ctx) {
        Impl& s = Impl::From(ctx);
        std::lock_guard lock(s.mutex);
        s.status.synced = synced;
        s.status.snrDb = snr;
    };
    c.name_of_ensemble = [](const std::string& name, int32_t, void* ctx) {
        Impl& s = Impl::From(ctx);
        std::lock_guard lock(s.mutex);
        s.status.ensemble = name;
    };
    c.serviceName = [](const std::string& name, int32_t, uint16_t, void* ctx) {
        Impl& s = Impl::From(ctx);
        std::lock_guard lock(s.mutex);
        if (std::find(s.status.services.begin(), s.status.services.end(), name) == s.status.services.end()) s.status.services.push_back(name);
    };
    c.fib_quality_Handler = [](int16_t percent, void* ctx) {
        Impl& s = Impl::From(ctx);
        std::lock_guard lock(s.mutex);
        s.status.signalDataPercent = percent;
    };
    c.audioOut_Handler = [](int16_t* samples, int count, int rate, bool stereo, void* ctx) {
        Impl& s = Impl::From(ctx);
        {
            std::lock_guard lock(s.mutex);
            s.status.sampleRate = rate;
            s.status.stereo = stereo;
        }
        if (s.audio && count > 0 && rate > 0) s.audio(samples, static_cast<std::size_t>(count), rate);
    };
    c.dataOut_Handler = [](const char* text, void* ctx) {
        Impl& s = Impl::From(ctx);
        std::lock_guard lock(s.mutex);
        s.status.label = text ? text : "";
    };
    c.bytesOut_Handler = [](uint8_t*, int16_t, uint8_t, void*) {};
    c.programdata_Handler = [](audiodata*, void*) {};
    c.program_quality_Handler = [](int16_t frames, int16_t, int16_t, void* ctx) {
        Impl& s = Impl::From(ctx);
        std::lock_guard lock(s.mutex);
        s.status.audioPercent = frames;
    };
    c.motdata_Handler = [](uint8_t* data, int size, const char*, int, void* ctx) {
        if (!data || size <= 0 || size > 4 * 1024 * 1024) return;
        auto picture = std::make_shared<const std::vector<std::uint8_t>>(data, data + size);
        Impl& s = Impl::From(ctx);
        std::lock_guard lock(s.mutex);
        s.status.picture = std::move(picture);
    };
    c.tii_data_Handler = [](tiiData*, void*) {};
    c.timeHandler = [](int, int, void*) {};
    d.handle = dabInit(&d.device, &c, nullptr, nullptr, &d);
    if (!d.handle) return false;
    dabStartProcessing(d.handle);
    return true;
}

void Receiver::Stop() {
    Impl& d = *_impl;
    if (!d.handle) return;
    dabStop(d.handle);
    dabExit(d.handle);
    d.handle = nullptr;
}

void Receiver::Push(std::span<const hl2::protocol2::IqSampleF> samples) {
    Impl& d = *_impl;
    std::lock_guard lock(d.device.mutex);
    for (const auto& s : samples) d.device.queue.emplace_back(s.i, s.q);
    constexpr std::size_t kMax = 2 * kSampleRateHz;
    if (d.device.queue.size() > kMax) d.device.queue.erase(d.device.queue.begin(), d.device.queue.end() - static_cast<std::ptrdiff_t>(kMax));
}

bool Receiver::Select(const std::string& service) {
    Impl& d = *_impl;
    if (!d.handle || !is_audioService(d.handle, service)) return false;
    audiodata data{};
    dataforAudioService(d.handle, service, data, 0);
    if (!data.defined) return false;
    dabReset_msc(d.handle);
    set_audioChannel(d.handle, data);
    std::lock_guard lock(d.mutex);
    d.status.label.clear();
    d.status.picture.reset();
    d.status.audioPercent = -1;
    d.status.sampleRate = 0;
    d.status.programType = data.programType;
    d.status.bitRate = data.bitRate;
    d.status.dabPlus = data.ASCTy == 077;   // HE-AAC, which is what DAB+ is
    return true;
}

Status Receiver::Snapshot() const {
    std::lock_guard lock(_impl->mutex);
    return _impl->status;
}

} // namespace hl2::dab

#endif
