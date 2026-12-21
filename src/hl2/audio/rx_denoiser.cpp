#include "hl2/audio/rx_denoiser.hpp"

#include <rnnoise.h>
#include <specbleach_denoiser.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace hl2::audio {

namespace {

class RnNoise final : public FrameDenoiser {
public:
    RnNoise() : _state(rnnoise_create(nullptr)), _size(static_cast<std::size_t>(rnnoise_get_frame_size())), _scaled(_size) {}
    ~RnNoise() override {
        if (_state) rnnoise_destroy(_state);
    }
    RnNoise(const RnNoise&) = delete;
    RnNoise& operator=(const RnNoise&) = delete;

    std::size_t FrameSize() const override { return _size; }

    void Process(const float* in, float* out) override {
        if (!_state) {
            std::copy_n(in, _size, out);
            return;
        }
        // RNNoise works in 16-bit sample values.
        for (std::size_t i = 0; i < _size; ++i) _scaled[i] = in[i] * 32768.0f;
        rnnoise_process_frame(_state, out, _scaled.data());
        for (std::size_t i = 0; i < _size; ++i) out[i] /= 32768.0f;
    }

private:
    DenoiseState* _state;
    std::size_t _size;
    std::vector<float> _scaled;
};

class SpectralNr final : public FrameDenoiser {
public:
    explicit SpectralNr(specbleach_denoiser* state) : _state(state) { TuneSpectral({}); }
    ~SpectralNr() override { specbleach_denoiser_free(_state); }
    SpectralNr(const SpectralNr&) = delete;
    SpectralNr& operator=(const SpectralNr&) = delete;

    std::size_t FrameSize() const override { return 480; }

    void Process(const float* in, float* out) override {
        if (!specbleach_denoiser_process(_state, 480, in, out)) std::copy_n(in, 480, out);
    }

    void TuneSpectral(const SpectralNrSettings& settings) override {
        SpecbleachDenoiserParameters p = specbleach_denoiser_get_default_parameters();
        p.learn_noise = SPECBLEACH_LEARN_OFF;
        p.adaptive_noise = true;   // keep following the band's noise; there is no profile to capture
        p.noise_estimation_method = SPECBLEACH_NOISE_ESTIMATION_SPP_MMSE;
        p.smoothing_mode = SPECBLEACH_SMOOTHING_TEMPORAL;
        p.reduction_gain = std::pow(10.0f, -std::clamp(settings.reductionDb, 0.0f, 40.0f) / 20.0f);
        p.tonal_reduction_gain = p.reduction_gain;
        p.smoothing_factor = std::clamp(settings.smoothing, 0.0f, 100.0f) / 100.0f;
        p.whitening_factor = std::clamp(settings.whitening, 0.0f, 100.0f) / 100.0f;
        specbleach_denoiser_load_parameters(_state, &p, SPECBLEACH_PARAMETERS_SIZE);
    }

private:
    specbleach_denoiser* _state;
};

long long NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

} // namespace

std::unique_ptr<FrameDenoiser> MakeRnNoiseDenoiser() { return std::make_unique<RnNoise>(); }

std::unique_ptr<FrameDenoiser> MakeSpectralDenoiser() {
    // 32 ms slices: long enough to tell speech from hiss, short enough not to be heard as a delay.
    specbleach_denoiser* state = specbleach_denoiser_initialize(48000, 32.0f, 0);
    if (!state) return nullptr;
    return std::make_unique<SpectralNr>(state);
}

void NoiseCutLevel::Add(double powerIn, double powerOut, std::size_t samples) {
    if (samples == 0) return;
    const double count = static_cast<double>(samples);
    const double keep = std::exp(-count / 16000.0);
    _in = _in * keep + powerIn / count * (1.0 - keep);
    _out = _out * keep + powerOut / count * (1.0 - keep);
    const double cut = _in > 1e-12 ? 10.0 * std::log10(_in / std::max(_out, 1e-12)) : 0.0;
    _db.store(static_cast<float>(std::clamp(cut, 0.0, 60.0)), std::memory_order_relaxed);
    _addedMs.store(NowMs(), std::memory_order_relaxed);
}

float NoiseCutLevel::Db() const {
    return NowMs() - _addedMs.load(std::memory_order_relaxed) < 500 ? _db.load(std::memory_order_relaxed) : 0.0f;
}

void NoiseCutLevel::Reset() {
    _in = _out = 0.0;
    _db.store(0.0f, std::memory_order_relaxed);
}

double SumOfSquares(const float* samples, std::size_t count) {
    double sum = 0.0;
    for (std::size_t i = 0; i < count; ++i) sum += static_cast<double>(samples[i]) * samples[i];
    return sum;
}

void StreamDenoiser::Use(std::unique_ptr<FrameDenoiser> engine) {
    std::unique_ptr<FrameDenoiser> old;   // destroyed after the lock is let go
    {
        const std::lock_guard lock(_mutex);
        old = std::exchange(_engine, std::move(engine));
        if (_engine) {
            _engine->Tune(_limitDb, _postFilter);
            _engine->TuneSpectral(_spectral);
        }
        _running = false;
        _gaveUp = false;
    }
}

void StreamDenoiser::Tune(float limitDb, float postFilter) {
    const std::lock_guard lock(_mutex);
    _limitDb = limitDb;
    _postFilter = postFilter;
    if (_engine) _engine->Tune(limitDb, postFilter);
}

void StreamDenoiser::TuneSpectral(const SpectralNrSettings& settings) {
    const std::lock_guard lock(_mutex);
    _spectral = settings;
    if (_engine) _engine->TuneSpectral(settings);
}

void StreamDenoiser::Process(std::vector<float>& audio, bool wanted) {
    const std::lock_guard lock(_mutex);
    if (!wanted || !_engine) {
        _running = false;
        _cut.Reset();
        return;
    }
    const std::size_t frame = _engine->FrameSize();
    if (!_running) {
        _in.clear();
        _out.assign(frame, 0.0f);   // one frame of silence in hand, so there is always enough to give back
        _cut.Reset();
        _running = true;
    }
    const double heard = SumOfSquares(audio.data(), audio.size());
    _in.insert(_in.end(), audio.begin(), audio.end());
    std::size_t done = 0;
    for (; done + frame <= _in.size(); done += frame) {
        const std::size_t at = _out.size();
        _out.resize(at + frame);
        _engine->Process(_in.data() + done, _out.data() + at);
    }
    _gaveUp = _engine->GaveUp();
    _in.erase(_in.begin(), _in.begin() + static_cast<std::ptrdiff_t>(done));
    std::copy_n(_out.begin(), audio.size(), audio.begin());
    _out.erase(_out.begin(), _out.begin() + static_cast<std::ptrdiff_t>(audio.size()));
    _cut.Add(heard, SumOfSquares(audio.data(), audio.size()), audio.size());
}

} // namespace hl2::audio
