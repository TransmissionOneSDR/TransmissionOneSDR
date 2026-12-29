#include "hl2/freedv/freedv_resampler.hpp"

#include <stdexcept>

// Real WDSP header - resample.h declares BOTH a complex-double "resample"
// API and the mono-float "resampleF" API used here in one file (see its
// own two-part layout); only the resampleF half is used. WDSP's own
// headers have no extern "C" guard (same gotcha wdsp_channel.cpp's own
// remarks document for comm.h/channel.h/etc.) - without this wrapper, the
// resampleF symbols get C++ name-mangled here while wdsp.lib exports them
// with plain C linkage (it's compiled as C, see third_party/wdsp/
// CMakeLists.txt's own C_STANDARD property), producing unresolved-external
// link errors that only show up once something actually links this TU's
// object file into an executable - confirmed live.
extern "C" {
#include "resample.h"
}

namespace hl2::freedv {

Resampler::Resampler(int inRateHz, int outRateHz) {
    // run=1, size=0, in=nullptr, out=nullptr - real per-call values are
    // set directly on the struct (it's fully exposed in resample.h) just
    // before each xresampleF() call in Process(), matching how this
    // project's other WDSP wrappers reach into WDSP's own public structs
    // rather than only using its function API.
    auto* state = create_resampleF(1, 0, nullptr, nullptr, inRateHz, outRateHz);
    if (!state) {
        throw std::runtime_error("hl2::freedv::Resampler: create_resampleF failed (invalid rate?)");
    }
    _state = state;
    _l = state->L;
    _m = state->M;
}

Resampler::~Resampler() {
    if (_state) destroy_resampleF(static_cast<RESAMPLEF>(_state));
}

void Resampler::Reset() {
    flush_resampleF(static_cast<RESAMPLEF>(_state));
}

void Resampler::Process(std::span<const float> in, std::vector<float>& out) {
    if (in.empty()) return;

    auto* state = static_cast<RESAMPLEF>(_state);

    // Worst-case output count for `in.size()` inputs is size*L/M plus a
    // small margin for phase carried over from the previous call (up to
    // L-1 extra samples) - see resample.c's own xresampleF phase-carry
    // loop for why this bound holds.
    _scratch.resize(in.size() * static_cast<size_t>(_l) / static_cast<size_t>(_m) + static_cast<size_t>(_l) + 1);

    // WDSP's C API takes non-const float* for `in` (it only ever reads
    // from it inside xresampleF, never writes) - const_cast is safe here,
    // not a workaround for a real mutation.
    state->in = const_cast<float*>(in.data());
    state->out = _scratch.data();
    state->size = static_cast<int>(in.size());

    int produced = xresampleF(state);
    out.insert(out.end(), _scratch.begin(), _scratch.begin() + produced);
}

} // namespace hl2::freedv
