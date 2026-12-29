#include "hl2/dv/voice_decoder.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <numbers>
#include <thread>
#include <vector>

#include "hl2/rx888/ddc.hpp"   // DesignLowPass

#ifdef HL2_HAVE_DV
#include "dv_core.h"
#endif

namespace hl2::dv {

namespace {
std::atomic<bool> gInUse{false};
constexpr std::size_t kMaxQueued = 48000;   // a second; beyond that the decoder has fallen behind and old sound is dropped
}

struct VoiceDecoder::Impl {
    std::vector<float> taps = hl2::rx888::DesignLowPass(192000.0, 6250.0, 9000.0, 50.0);   // one 12.5 kHz channel
    std::vector<std::complex<float>> history = std::vector<std::complex<float>>(taps.size() * 2);
    std::size_t at = 0;
    int count = 0;
    std::complex<float> last{1.0f, 0.0f};

    std::mutex mutex;
    std::condition_variable ready;
    std::deque<short> in;    // discriminator samples waiting for the decoder
    std::deque<short> out;   // decoded voice waiting to be played
    std::deque<short> block; // decoder thread's own copy, so it does not take the lock for every sample
    bool stop = false;
    std::thread thread;
    std::atomic<Status> status{Status::Searching};

    int Read(short* sample) {
        if (block.empty()) {
            std::unique_lock lock(mutex);
            ready.wait(lock, [this] { return stop || !in.empty(); });
            if (stop) return 0;
            block.swap(in);
        }
        *sample = block.front();
        block.pop_front();
        return 1;
    }
};

VoiceDecoder::VoiceDecoder() : _impl(std::make_unique<Impl>()) {}
VoiceDecoder::~VoiceDecoder() { Stop(); }

bool VoiceDecoder::Available() {
#ifdef HL2_HAVE_DV
    return true;
#else
    return false;
#endif
}

bool VoiceDecoder::Start(Mode mode, bool inverted) {
    Stop();
#ifdef HL2_HAVE_DV
    if (mode == Mode::Dmr && !kHasDmr) return false;
    bool expected = false;
    if (!gInUse.compare_exchange_strong(expected, true)) return false;
    Impl* impl = _impl.get();
    {
        std::lock_guard lock(impl->mutex);
        impl->stop = false;
        impl->in.clear();
        impl->out.clear();
    }
    impl->block.clear();
    impl->status = Status::Searching;
    impl->thread = std::thread([impl, mode, inverted] {
        dv_callbacks callbacks{};
        callbacks.context = impl;
        callbacks.next_sample = [](void* context, short* sample) { return static_cast<Impl*>(context)->Read(sample); };
        callbacks.audio = [](void* context, const short* data, int n) {
            auto* self = static_cast<Impl*>(context);
            std::lock_guard lock(self->mutex);
            self->out.insert(self->out.end(), data, data + n);
            while (self->out.size() > kMaxQueued) self->out.pop_front();
        };
        callbacks.sync = [](void* context, int type) {
            Status s = Status::Searching;
            if (type == 11 || type == 12) s = Status::DmrVoice;
            else if (type == 10 || type == 13) s = Status::DmrData;
            else if (type == 6 || type == 7) s = Status::DstarVoice;
            else if (type == 18 || type == 19) s = Status::DstarHeader;
            static_cast<Impl*>(context)->status = s;
        };
        dv_run(mode == Mode::Dstar ? DV_DSTAR : DV_DMR, inverted ? 1 : 0, &callbacks);
    });
    return true;
#else
    (void)mode;
    (void)inverted;
    return false;
#endif
}

void VoiceDecoder::Stop() {
    if (!_impl->thread.joinable()) return;
    {
        std::lock_guard lock(_impl->mutex);
        _impl->stop = true;
    }
    _impl->ready.notify_all();
    _impl->thread.join();
    _impl->status = Status::Searching;
    gInUse = false;
}

bool VoiceDecoder::Running() const { return _impl->thread.joinable(); }
Status VoiceDecoder::CurrentStatus() const { return _impl->status.load(); }

void VoiceDecoder::Process(std::span<const float> i, std::span<const float> q, std::span<float> audio) {
    Impl& s = *_impl;
    const std::size_t n = s.taps.size();
    // 5 kHz of deviation is full scale; DMR uses up to 1.9 kHz, D-STAR less.
    constexpr float kScale = static_cast<float>(20000.0 / (2.0 * std::numbers::pi * 5000.0 / 48000.0));
    std::vector<short> samples;
    samples.reserve(i.size() / 4 + 1);
    for (std::size_t k = 0; k < i.size() && k < q.size(); ++k) {
        s.history[s.at] = s.history[s.at + n] = {i[k], -q[k]};   // the application's I/Q is mirrored; this puts it the right way up
        s.at = (s.at + 1) % n;
        if (++s.count < 4) continue;
        s.count = 0;
        std::complex<float> sum{};
        const std::complex<float>* h = &s.history[s.at];
        for (std::size_t t = 0; t < n; ++t) sum += s.taps[t] * h[t];
        const std::complex<float> turn = sum * std::conj(s.last);
        s.last = sum;
        samples.push_back(static_cast<short>(std::clamp(std::atan2(turn.imag(), turn.real()) * kScale, -32000.0f, 32000.0f)));
    }
    std::fill(audio.begin(), audio.end(), 0.0f);
    {
        std::lock_guard lock(s.mutex);
        s.in.insert(s.in.end(), samples.begin(), samples.end());
        while (s.in.size() > kMaxQueued) s.in.pop_front();
        for (std::size_t k = 0; k < audio.size() && !s.out.empty(); ++k) {
            audio[k] = static_cast<float>(s.out.front()) / 65536.0f;
            s.out.pop_front();
        }
    }
    s.ready.notify_one();
}

} // namespace hl2::dv
