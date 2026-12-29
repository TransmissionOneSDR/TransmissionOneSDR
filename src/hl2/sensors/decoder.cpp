#include "hl2/sensors/decoder.hpp"

#include <algorithm>
#include <complex>
#include <cstdint>

#include "hl2/rx888/ddc.hpp"   // DesignLowPass

#ifdef HL2_HAVE_SENSORS
#include "sensors_core.h"
#endif

namespace hl2::sensors {

struct Decoder::Impl {
    std::vector<float> taps = hl2::rx888::DesignLowPass(2000000.0, 100000.0, 160000.0, 50.0);
    std::vector<std::complex<float>> history = std::vector<std::complex<float>>(taps.size() * 2);
    std::size_t at = 0;
    int count = 0;
    std::vector<std::int16_t> block;
    std::vector<Reading>* out = nullptr;
#ifdef HL2_HAVE_SENSORS
    sensors_core* core = nullptr;
#endif
};

Decoder::Decoder() : _impl(std::make_unique<Impl>()) {
#ifdef HL2_HAVE_SENSORS
    _impl->core = sensors_create(
        [](void* context, const char* model, const char* id, const char* values) {
            auto* self = static_cast<Impl*>(context);
            if (self->out) self->out->push_back({model, id, values});
        },
        _impl.get());
#endif
}

Decoder::~Decoder() {
#ifdef HL2_HAVE_SENSORS
    sensors_destroy(_impl->core);
#endif
}

bool Decoder::Available() {
#ifdef HL2_HAVE_SENSORS
    return true;
#else
    return false;
#endif
}

void Decoder::Feed(std::span<const hl2::protocol2::IqSampleF> samples, std::vector<Reading>& out) {
    Impl& s = *_impl;
    const std::size_t n = s.taps.size();
    for (const auto& sample : samples) {
        s.history[s.at] = s.history[s.at + n] = {sample.i, sample.q};
        s.at = (s.at + 1) % n;
        if (++s.count < 8) continue;
        s.count = 0;
        std::complex<float> sum{};
        const std::complex<float>* h = &s.history[s.at];
        for (std::size_t t = 0; t < n; ++t) sum += s.taps[t] * h[t];
        for (const float v : {sum.real(), sum.imag()}) s.block.push_back(static_cast<std::int16_t>(std::clamp(v * 32767.0f, -32767.0f, 32767.0f)));
        if (s.block.size() >= 2 * 32768) {   // about an eighth of a second
#ifdef HL2_HAVE_SENSORS
            s.out = &out;
            if (s.core) sensors_feed(s.core, s.block.data(), static_cast<unsigned>(s.block.size() / 2));
            s.out = nullptr;
#endif
            s.block.clear();
        }
    }
    (void)out;
}

} // namespace hl2::sensors
