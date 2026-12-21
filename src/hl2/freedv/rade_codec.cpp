#include "hl2/freedv/rade_codec.hpp"

#include "hl2/freedv/freedv_resampler.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>

extern "C" {
#include "rade_api.h"
#include "lpcnet.h"
#include "fargan.h"
}

// RADE V1 on the official rade_c built from source (third_party/radae_c), with Opus's LPCNet feature extractor in front of the
// encoder and its FARGAN vocoder behind the decoder. Both classes exchange only audio; the feature vectors stay in here.

namespace hl2::freedv {

namespace {

constexpr int kRadeModemSampleRate = RADE_MODEM_SAMPLE_RATE;   // 8000
constexpr int kRadeSpeechSampleRate = RADE_SPEECH_SAMPLE_RATE; // 16000
constexpr int kFarganWarmUpFrames = 5;                         // fargan_cont() starts from this many feature frames

rade* OpenRadeV1() {
    rade_initialize();
    return rade_open(nullptr, RADE_USE_C_ENCODER | RADE_USE_C_DECODER | RADE_VERBOSE_0);
}

} // namespace

// ---------------------------------------------------------------------
// RadeEncoder
// ---------------------------------------------------------------------

struct RadeEncoder::Impl {
    rade* handle = nullptr;
    LPCNetEncState* features = nullptr;
    Resampler rsIn;   // 48k speech -> 16k
    Resampler rsOut;  // 8k modem -> 48k

    int pcmPerCall = 0;
    float gain = 1.0f;

    std::vector<float> speechFifo; // accumulates 16k speech until a full call's worth is ready
    std::vector<float> f16Speech;  // rsIn scratch
    std::vector<float> featureBuf; // one rade_tx() call's feature frames
    std::vector<RADE_COMP> iqOut;  // rade_tx scratch
    std::vector<float> f8Modem;    // Re{iqOut} scratch, pre-rsOut

    Impl() : rsIn(48000, kRadeSpeechSampleRate), rsOut(kRadeModemSampleRate, 48000) {
        handle = OpenRadeV1();
        features = lpcnet_encoder_create();
        if (!handle || !features) {
            Close(); // the destructor does not run when the constructor throws
            throw std::runtime_error("hl2::freedv::RadeEncoder: could not open the RADE codec");
        }
        const int featuresPerCall = rade_n_features_in_out(handle);
        featureBuf.resize(static_cast<size_t>(featuresPerCall));
        pcmPerCall = featuresPerCall / NB_TOTAL_FEATURES * LPCNET_FRAME_SIZE;
        iqOut.resize(static_cast<size_t>(rade_n_tx_out(handle)));
        f8Modem.resize(iqOut.size());
    }

    ~Impl() { Close(); }

    void Close() {
        if (handle) rade_close(handle);
        if (features) lpcnet_encoder_destroy(features);
        handle = nullptr;
        features = nullptr;
    }
};

RadeEncoder::RadeEncoder() : _impl(std::make_unique<Impl>()) {}
RadeEncoder::~RadeEncoder() = default;

void RadeEncoder::Process(std::span<const float> speech48k, std::vector<float>& out) {
    if (speech48k.empty()) return;
    auto& impl = *_impl;

    impl.f16Speech.clear();
    impl.rsIn.Process(speech48k, impl.f16Speech);
    if (impl.f16Speech.empty()) return;

    impl.speechFifo.insert(impl.speechFifo.end(), impl.f16Speech.begin(), impl.f16Speech.end());

    while (static_cast<int>(impl.speechFifo.size()) >= impl.pcmPerCall) {
        for (int frame = 0; frame * LPCNET_FRAME_SIZE < impl.pcmPerCall; ++frame) {
            opus_int16 pcm[LPCNET_FRAME_SIZE];
            for (int i = 0; i < LPCNET_FRAME_SIZE; ++i) {
                const float s = impl.speechFifo[static_cast<size_t>(frame * LPCNET_FRAME_SIZE + i)] * 32768.0f;
                pcm[i] = static_cast<opus_int16>(std::clamp(s, -32768.0f, 32767.0f));
            }
            lpcnet_compute_single_frame_features(impl.features, pcm, impl.featureBuf.data() + frame * NB_TOTAL_FEATURES, 0);
        }
        impl.speechFifo.erase(impl.speechFifo.begin(), impl.speechFifo.begin() + impl.pcmPerCall);

        const int written = rade_tx(impl.handle, impl.iqOut.data(), impl.featureBuf.data());
        if (written <= 0) continue;

        // The audio sent over an SSB radio is simply the real part of the modem signal.
        for (int i = 0; i < written; ++i) impl.f8Modem[static_cast<size_t>(i)] = impl.iqOut[static_cast<size_t>(i)].real * impl.gain;
        impl.rsOut.Process(std::span<const float>(impl.f8Modem.data(), static_cast<size_t>(written)), out);
    }
}

void RadeEncoder::Reset() {
    auto& impl = *_impl;
    impl.rsIn.Reset();
    impl.rsOut.Reset();
    impl.speechFifo.clear();
}

void RadeEncoder::SetOutputGain(float linearGain) { _impl->gain = linearGain; }
int RadeEncoder::ModemSampleRate() const noexcept { return kRadeModemSampleRate; }
int RadeEncoder::SpeechSampleRate() const noexcept { return kRadeSpeechSampleRate; }

// ---------------------------------------------------------------------
// RadeDecoder
// ---------------------------------------------------------------------

struct RadeDecoder::Impl {
    rade* handle = nullptr;
    FARGANState vocoder{};
    int warmUpFrames = 0;                                   // feature frames collected so far for fargan_cont()
    float warmUp[kFarganWarmUpFrames * NB_FEATURES] = {};

    Resampler rsIn;   // 48k modem -> 8k
    Resampler rsOut;  // 16k speech -> 48k

    std::vector<float> clean48k;    // the input with anything not a number taken out
    std::vector<RADE_COMP> iqFifo;  // accumulates 8k IQ until rade_nin() is satisfied
    std::vector<float> f8Modem;     // rsIn scratch (real)
    std::vector<float> featuresOut; // rade_rx scratch
    std::vector<float> eooOut;      // rade_rx's end-of-over bits (not used here)
    std::vector<float> speech;      // decoded 16k speech of one rade_rx() call

    SyncStatus status;

    Impl() : rsIn(48000, kRadeModemSampleRate), rsOut(kRadeSpeechSampleRate, 48000) {
        handle = OpenRadeV1();
        if (!handle) throw std::runtime_error("hl2::freedv::RadeDecoder: could not open the RADE codec");
        featuresOut.resize(static_cast<size_t>(rade_n_features_in_out(handle)));
        eooOut.resize(static_cast<size_t>(std::max(rade_n_eoo_bits(handle), 1)));
        ResetVocoder();
    }

    ~Impl() {
        if (handle) rade_close(handle);
    }

    void ResetVocoder() {
        fargan_init(&vocoder);
        warmUpFrames = 0;
    }

    // One frame of features in; appends one frame of 16k speech once the vocoder has warmed up.
    void Synthesize(const float* frame) {
        if (warmUpFrames < kFarganWarmUpFrames) {
            std::memcpy(warmUp + warmUpFrames * NB_FEATURES, frame, NB_FEATURES * sizeof(float));
            if (++warmUpFrames == kFarganWarmUpFrames) {
                float silence[FARGAN_CONT_SAMPLES] = {};
                fargan_cont(&vocoder, silence, warmUp);
            }
            return;
        }
        float pcm[LPCNET_FRAME_SIZE];
        fargan_synthesize(&vocoder, pcm, frame);
        speech.insert(speech.end(), pcm, pcm + LPCNET_FRAME_SIZE);
    }
};

RadeDecoder::RadeDecoder() : _impl(std::make_unique<Impl>()) {}
RadeDecoder::~RadeDecoder() = default;

void RadeDecoder::Process(std::span<const float> modem48k, std::vector<float>& out) {
    if (modem48k.empty()) return;
    auto& impl = *_impl;

    // One sample that is not a number would stay in the resampler and the modem's running figures: replace it with silence.
    impl.clean48k.assign(modem48k.begin(), modem48k.end());
    for (float& s : impl.clean48k)
        if (!std::isfinite(s)) s = 0.0f;

    impl.f8Modem.clear();
    impl.rsIn.Process(impl.clean48k, impl.f8Modem);
    if (impl.f8Modem.empty()) return;

    // A real signal (this app's SSB receive audio) carries half of what rade_rx() expects of a complex one: doubling it restores
    // unit amplitude, making up for what taking the real part threw away at the transmitter.
    const size_t base = impl.iqFifo.size();
    impl.iqFifo.resize(base + impl.f8Modem.size());
    for (size_t i = 0; i < impl.f8Modem.size(); ++i) impl.iqFifo[base + i] = RADE_COMP{impl.f8Modem[i] * 2.0f, 0.0f};

    for (;;) {
        // Asked before every call: it changes with the modem's timing.
        const int nin = rade_nin(impl.handle);
        if (nin <= 0 || static_cast<int>(impl.iqFifo.size()) < nin) break;

        int hasEoo = 0;
        const int nOut = rade_rx(impl.handle, impl.featuresOut.data(), &hasEoo, impl.eooOut.data(), impl.iqFifo.data());
        impl.iqFifo.erase(impl.iqFifo.begin(), impl.iqFifo.begin() + nin);

        impl.status.synced = rade_sync(impl.handle) != 0;
        impl.status.snrDb = static_cast<float>(rade_snrdB_3k_est(impl.handle));

        // A new over starts the vocoder afresh.
        if (!impl.status.synced && nOut <= 0) impl.ResetVocoder();

        impl.speech.clear();
        for (int frame = 0; frame < nOut / NB_TOTAL_FEATURES; ++frame) impl.Synthesize(impl.featuresOut.data() + frame * NB_TOTAL_FEATURES);
        if (!impl.speech.empty()) impl.rsOut.Process(impl.speech, out);
    }
}

void RadeDecoder::Reset() {
    auto& impl = *_impl;
    impl.rsIn.Reset();
    impl.rsOut.Reset();
    impl.iqFifo.clear();
    impl.ResetVocoder();
    impl.status = SyncStatus{};
}

SyncStatus RadeDecoder::Status() const { return _impl->status; }

} // namespace hl2::freedv
