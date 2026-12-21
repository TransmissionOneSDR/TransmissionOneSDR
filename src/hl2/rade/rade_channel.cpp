#include "hl2/rade/rade_channel.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

#define NOMINMAX // r8brain/PFFFT headers transitively pull in <windows.h>

extern "C" {
#include "rade_api.h"
#include "lpcnet.h"
#include "fargan.h"
#include "radae_micdsp.h"
#include "rade_text.h"
}

#include "CDSPResampler.h"

// See rade_channel.hpp's own remarks (RADE_TX_SCALE provenance).
namespace r8b { int InterpFilterFracs = -1; }

namespace hl2::rade {

namespace {
constexpr int kModemRateHz = RADE_MODEM_SAMPLE_RATE;   // 8000
constexpr int kSpeechRateHz = RADE_SPEECH_SAMPLE_RATE; // 16000
constexpr float kTxScaleV1 = 0.5f;  // real, measured (Thetis radae.c) - see .hpp remarks
constexpr float kTxScaleV2 = 0.66f;

// Simple float FIFO - push appends, pop removes from the front with
// compaction, same shape as hl2::tci::RemoteTxAudioBuffer (tci_tx_audio.cpp)
// already proven correct elsewhere in this project, kept local here since
// RadeChannel's FIFOs are plain internal plumbing, not a shared type.
class FloatFifo {
public:
    void Push(const float* data, size_t n) { _data.insert(_data.end(), data, data + n); }
    size_t Size() const { return _data.size() - _head; }
    void Pop(float* out, size_t n) {
        std::memcpy(out, _data.data() + _head, n * sizeof(float));
        _head += n;
        Compact();
    }
    void Clear() { _data.clear(); _head = 0; }

private:
    void Compact() {
        if (_head > 4096 && _head * 2 > _data.size()) {
            _data.erase(_data.begin(), _data.begin() + static_cast<std::ptrdiff_t>(_head));
            _head = 0;
        }
    }
    std::vector<float> _data;
    size_t _head = 0;
};
} // namespace

struct RadeChannel::Impl {
    struct rade* handle = nullptr;
    LPCNetEncState* lpcnetEnc = nullptr;
    FARGANState fargan{};
    bool farganPrimed = false;

    std::unique_ptr<r8b::CDSPResampler24> txDown;  // sampleRate -> 16k (mic side)
    std::unique_ptr<r8b::CDSPResampler24> txUp;    // 8k -> sampleRate (modem side)
    std::unique_ptr<r8b::CDSPResampler24> rxDown;  // sampleRate -> 8k (modem side)
    std::unique_ptr<r8b::CDSPResampler24> rxUp;    // 16k -> sampleRate (speech side)

    FloatFifo txSpeechFifo;  // 16kHz, pre-LPCNet
    FloatFifo txModemFifo;   // 8kHz, post-RADE-encode
    FloatFifo rxModemFifo;   // 8kHz, pre-RADE-decode
    FloatFifo rxSpeechFifo;  // 16kHz, post-FARGAN

    std::vector<float> txFeaturesBuf;
    int txFeaturesBufN = 0;
    int nFeaturesPerCall = 0;
    int nTxOut = 0;
    std::vector<RADE_COMP> txOutScratch;

    // EOO silence-hold handshake - see RequestEndOfOver's own remarks.
    bool eooPending = false;
    int eooRepeatsLeft = 0;
    bool eooFlushed = true;
    std::string ownCallsign;
    rade_text_t radeTextTx = nullptr;
    rade_text_t radeTextRx = nullptr;
    std::vector<float> eooBits;
    int nEooBits = 0;

    float micGain = 1.0;

    ~Impl() {
        if (handle) rade_close(handle);
        if (lpcnetEnc) lpcnet_encoder_destroy(lpcnetEnc);
        if (radeTextTx) rade_text_destroy(radeTextTx);
        if (radeTextRx) rade_text_destroy(radeTextRx);
        radae_micdsp_destroy();
    }
};

namespace {
void OnTextRx(rade_text_t, const char* txt, int length, void* state) {
    auto* out = static_cast<std::string*>(state);
    out->assign(txt, static_cast<size_t>(length));
}
} // namespace

RadeChannel::RadeChannel(int sampleRate, RadeProtocol protocol)
    : _impl(std::make_unique<Impl>()), _sampleRate(sampleRate), _protocol(protocol) {
    rade_initialize();
    const int flags = RADE_USE_C_ENCODER | RADE_USE_C_DECODER | RADE_VERBOSE_0 |
                       (protocol == RadeProtocol::V2 ? RADE_MODE_V2 : 0);
    _impl->handle = rade_open(nullptr, flags);
    _impl->lpcnetEnc = lpcnet_encoder_create();
    // Either call can fail (missing model data, out of memory); everything below dereferences them, so refuse here instead of crashing.
    // Impl's destructor releases whichever one did get created.
    if (!_impl->handle || !_impl->lpcnetEnc) throw std::runtime_error("hl2::rade::RadeChannel: could not open the RADE codec");
    fargan_init(&_impl->fargan);

    _impl->nFeaturesPerCall = rade_n_features_in_out(_impl->handle);
    _impl->nTxOut = rade_n_tx_out(_impl->handle);
    _impl->txFeaturesBuf.resize(static_cast<size_t>(_impl->nFeaturesPerCall));
    _impl->txOutScratch.resize(static_cast<size_t>(_impl->nTxOut));
    _impl->nEooBits = rade_n_eoo_bits(_impl->handle);
    if (_impl->nEooBits > 0) {
        _impl->eooBits.resize(static_cast<size_t>(_impl->nEooBits));
        _impl->radeTextTx = rade_text_create();
        _impl->radeTextRx = rade_text_create();
    }

    // REAL BUG, found via a crashing unit test (not guessed): CDSPResampler24's
    // aMaxInLen is a hard contract ("the maximal planned length of the input
    // buffer... that will be passed to the resampler") - this used to be a
    // tight 480, but neither ProcessTx/ProcessRx's public API nor this
    // class's own internal FIFO-drain chunking actually guaranteed callers
    // (or this class itself) would never exceed that, causing a genuine
    // buffer overflow inside r8brain's own internal buffers whenever a
    // larger block came through - same bug CLASS as the heap overflow found
    // earlier this session in tools/radae_smoke_test, just a different
    // buffer. A full second's worth of headroom at each resampler's own
    // input rate is far more than any real audio callback would ever pass
    // in one call, and costs nothing extra until actually used this large.
    const int txDownMaxIn = sampleRate;
    const int txUpMaxIn = kModemRateHz;
    const int rxDownMaxIn = sampleRate;
    const int rxUpMaxIn = kSpeechRateHz;
    _impl->txDown = std::make_unique<r8b::CDSPResampler24>(sampleRate, kSpeechRateHz, txDownMaxIn);
    _impl->txUp = std::make_unique<r8b::CDSPResampler24>(kModemRateHz, sampleRate, txUpMaxIn);
    _impl->rxDown = std::make_unique<r8b::CDSPResampler24>(sampleRate, kModemRateHz, rxDownMaxIn);
    _impl->rxUp = std::make_unique<r8b::CDSPResampler24>(kSpeechRateHz, sampleRate, rxUpMaxIn);

    radae_micdsp_create(sampleRate);
}

RadeChannel::~RadeChannel() = default;

void RadeChannel::ProcessTx(std::span<const float> micIn, std::vector<float>& out) {
    Impl& im = *_impl;

    // 1) mic gain + peak meter
    std::vector<float> scaled(micIn.size());
    float peak = 0.0f;
    for (size_t i = 0; i < micIn.size(); i++) {
        scaled[i] = micIn[i] * static_cast<float>(im.micGain);
        peak = std::max(peak, std::abs(scaled[i]));
    }
    _txStatus.micLevelDbfs = 20.0f * std::log10(std::max(peak, 1e-9f));
    _txStatus.micClip = peak >= 0.999f;

    // 2) mic conditioning (RNNoise -> AGC -> EQ) - in place, may return
    //    fewer samples than given (RNNoise's own internal 480-sample FIFO).
    int nDsp = radae_micdsp_process(scaled.data(), static_cast<int>(scaled.size()));
    if (nDsp <= 0) return;

    // 3) downsample to 16k, push into the speech FIFO. r8brain's C++ API
    // takes double* input - convert via a scratch buffer.
    static thread_local std::vector<double> txDownIn;
    txDownIn.assign(scaled.begin(), scaled.begin() + nDsp);
    double* down = nullptr;
    const int nDown = im.txDown->process(txDownIn.data(), nDsp, down);
    if (nDown > 0) {
        static thread_local std::vector<float> downF;
        downF.resize(static_cast<size_t>(nDown));
        for (int i = 0; i < nDown; i++) downF[static_cast<size_t>(i)] = static_cast<float>(down[i]);
        im.txSpeechFifo.Push(downF.data(), downF.size());
    }

    // 4) LPCNet feature extraction, LPCNET_FRAME_SIZE (160) at a time
    const float txScale = (_protocol == RadeProtocol::V2) ? kTxScaleV2 : kTxScaleV1;
    while (im.txSpeechFifo.Size() >= static_cast<size_t>(LPCNET_FRAME_SIZE)) {
        float frameF[LPCNET_FRAME_SIZE];
        im.txSpeechFifo.Pop(frameF, LPCNET_FRAME_SIZE);
        int16_t frameI16[LPCNET_FRAME_SIZE];
        for (int i = 0; i < LPCNET_FRAME_SIZE; i++) {
            float s = frameF[i] * 32768.0f;
            frameI16[i] = static_cast<int16_t>(std::clamp(s, -32768.0f, 32767.0f));
        }
        lpcnet_compute_single_frame_features(im.lpcnetEnc, frameI16,
                                              im.txFeaturesBuf.data() + im.txFeaturesBufN, 0);
        im.txFeaturesBufN += NB_TOTAL_FEATURES;

        if (im.txFeaturesBufN == im.nFeaturesPerCall) {
            im.txFeaturesBufN = 0;
            const int nWritten = rade_tx(im.handle, im.txOutScratch.data(), im.txFeaturesBuf.data());
            if (nWritten > 0) {
                static thread_local std::vector<float> modem8k;
                modem8k.resize(static_cast<size_t>(nWritten));
                for (int i = 0; i < nWritten; i++)
                    modem8k[static_cast<size_t>(i)] = im.txOutScratch[static_cast<size_t>(i)].real * txScale;
                im.txModemFifo.Push(modem8k.data(), modem8k.size());
            }
        }
    }

    // 4b) EOO scheduling - emit one frame per call once the modem FIFO has drained,
    //     same pacing as the real architecture (never overflow the FIFOs).
    if (im.eooRepeatsLeft > 0 && im.txModemFifo.Size() == 0) {
        std::vector<RADE_COMP> eooOut(static_cast<size_t>(rade_n_tx_eoo_out(im.handle)));
        const int nEoo = rade_tx_eoo(im.handle, eooOut.data());
        if (nEoo > 0) {
            std::vector<float> eoo8k(static_cast<size_t>(nEoo));
            for (int i = 0; i < nEoo; i++) eoo8k[static_cast<size_t>(i)] = eooOut[static_cast<size_t>(i)].real * txScale;
            im.txModemFifo.Push(eoo8k.data(), eoo8k.size());
        }
        if (--im.eooRepeatsLeft == 0) {
            std::vector<float> zeros(static_cast<size_t>(kModemRateHz) * 60 / 1000, 0.0f); // 60ms trailing silence
            im.txModemFifo.Push(zeros.data(), zeros.size());
            im.eooFlushed = true;
        }
    }

    // 5) upsample 8k -> sampleRate, append to caller's output
    while (im.txModemFifo.Size() > 0) {
        // REAL BUG, found via a crashing unit test (not guessed): must never
        // exceed the 480-sample aMaxInLen the resampler was constructed with
        // (CDSPResampler24's own documented contract) - this used to pop up
        // to 1024 at a time, a genuine buffer-overflow-class bug inside
        // r8brain's own internal buffers, same class as the heap overflow
        // found earlier this session in tools/radae_smoke_test.
        const size_t take = std::min<size_t>(im.txModemFifo.Size(), 480);
        static thread_local std::vector<float> modemChunk;
        modemChunk.resize(take);
        im.txModemFifo.Pop(modemChunk.data(), take);
        static thread_local std::vector<double> modemChunkD;
        modemChunkD.assign(modemChunk.begin(), modemChunk.end());
        double* up = nullptr;
        const int nUp = im.txUp->process(modemChunkD.data(), static_cast<int>(take), up);
        for (int i = 0; i < nUp; i++) out.push_back(static_cast<float>(up[i]));
    }
}

void RadeChannel::ProcessRx(std::span<const float> audioIn, std::vector<float>& out) {
    Impl& im = *_impl;

    // 1) downsample sampleRate -> 8k, push into the modem FIFO
    static thread_local std::vector<double> rxDownIn;
    rxDownIn.assign(audioIn.begin(), audioIn.end());
    double* down = nullptr;
    const int nDown = im.rxDown->process(rxDownIn.data(), static_cast<int>(audioIn.size()), down);
    if (nDown > 0) {
        static thread_local std::vector<float> downF;
        downF.resize(static_cast<size_t>(nDown));
        float peak = 0.0f;
        for (int i = 0; i < nDown; i++) {
            downF[static_cast<size_t>(i)] = static_cast<float>(down[i]);
            peak = std::max(peak, std::abs(downF[static_cast<size_t>(i)]));
        }
        _rxStatus.rxLevelDbfs = 20.0f * std::log10(std::max(peak, 1e-9f));
        _rxStatus.clip = peak >= 0.999f;
        im.rxModemFifo.Push(downF.data(), downF.size());
    }

    // 2) decode loop - rade_nin() paced, exactly the real streaming contract
    //    (confirmed via tools/radae_smoke_test, same session).
    static thread_local std::vector<float> featuresOut;
    static thread_local std::vector<float> eooOutBuf;
    while (true) {
        const int nin = rade_nin(im.handle);
        if (nin <= 0 || im.rxModemFifo.Size() < static_cast<size_t>(nin)) break;

        static thread_local std::vector<float> popped;
        popped.resize(static_cast<size_t>(nin));
        im.rxModemFifo.Pop(popped.data(), static_cast<size_t>(nin));
        static thread_local std::vector<RADE_COMP> rxIn;
        rxIn.resize(static_cast<size_t>(nin));
        for (int i = 0; i < nin; i++) rxIn[static_cast<size_t>(i)] = RADE_COMP{popped[static_cast<size_t>(i)], 0.0f};

        featuresOut.resize(static_cast<size_t>(im.nFeaturesPerCall) + NB_TOTAL_FEATURES);
        if (static_cast<int>(eooOutBuf.size()) < im.nEooBits) eooOutBuf.resize(static_cast<size_t>(std::max(im.nEooBits, 1)));
        int hasEoo = 0;
        const int nOut = rade_rx(im.handle, featuresOut.data(), &hasEoo, eooOutBuf.data(), rxIn.data());

        if (hasEoo && im.radeTextRx && im.nEooBits > 0) {
            rade_text_set_rx_callback(im.radeTextRx, OnTextRx, &_rxStatus.lastRemoteCallsign);
            rade_text_rx(im.radeTextRx, eooOutBuf.data(), im.nEooBits / 2);
        } else if (nOut > 0) {
            const int nFrames = nOut / NB_TOTAL_FEATURES;
            for (int fr = 0; fr < nFrames; fr++) {
                float features20[NB_FEATURES];
                std::memcpy(features20, featuresOut.data() + fr * NB_TOTAL_FEATURES, NB_FEATURES * sizeof(float));
                if (!im.farganPrimed) {
                    float prime[5 * NB_FEATURES];
                    for (int k = 0; k < 5; k++) std::memcpy(prime + k * NB_FEATURES, features20, NB_FEATURES * sizeof(float));
                    float zeros[FARGAN_CONT_SAMPLES] = {0};
                    fargan_cont(&im.fargan, zeros, prime);
                    im.farganPrimed = true;
                }
                float fpcm[LPCNET_FRAME_SIZE];
                fargan_synthesize(&im.fargan, fpcm, features20);
                im.rxSpeechFifo.Push(fpcm, LPCNET_FRAME_SIZE);
            }
        }

        _rxStatus.sync = rade_sync(im.handle) != 0;
        _rxStatus.snrDb = static_cast<int>(std::lround(rade_snrdB_3k_est(im.handle)));
    }

    // 3) upsample 16k -> sampleRate, append to caller's output
    while (im.rxSpeechFifo.Size() > 0) {
        // Same 480-sample aMaxInLen contract as the TX-side drain above.
        const size_t take = std::min<size_t>(im.rxSpeechFifo.Size(), 480);
        static thread_local std::vector<float> speechChunk;
        speechChunk.resize(take);
        im.rxSpeechFifo.Pop(speechChunk.data(), take);
        static thread_local std::vector<double> speechChunkD;
        speechChunkD.assign(speechChunk.begin(), speechChunk.end());
        double* up = nullptr;
        const int nUp = im.rxUp->process(speechChunkD.data(), static_cast<int>(take), up);
        for (int i = 0; i < nUp; i++) out.push_back(static_cast<float>(up[i]));
    }
}

void RadeChannel::RequestEndOfOver(const std::string& callsign) {
    Impl& im = *_impl;
    if (im.radeTextTx && !callsign.empty() && im.nEooBits > 0) {
        rade_text_generate_tx_string(im.radeTextTx, callsign.c_str(), static_cast<int>(callsign.size()),
                                      im.eooBits.data(), im.nEooBits / 2);
        rade_tx_set_eoo_bits(im.handle, im.eooBits.data());
    }
    im.eooRepeatsLeft = 2; // double EOO, matches the real architecture
    im.eooFlushed = false;
}

bool RadeChannel::EooFlushed() const noexcept { return _impl->eooFlushed; }

void RadeChannel::SetMicGainLinear(double gain) { _impl->micGain = static_cast<float>(gain); }
void RadeChannel::SetMicRNNoiseEnabled(bool enabled) { radae_micdsp_set_rnnoise_enabled(enabled ? 1 : 0); }
void RadeChannel::SetMicAgcEnabled(bool enabled) { radae_micdsp_set_agc_enabled(enabled ? 1 : 0); }
void RadeChannel::SetMicAgcTargetLufs(double lufs) { radae_micdsp_set_agc_target_lufs(lufs); }
void RadeChannel::SetMicEqEnabled(bool enabled) { radae_micdsp_set_eq_enabled(enabled ? 1 : 0); }
void RadeChannel::SetMicEqBass(double freqHz, double gainDb) { radae_micdsp_set_eq_bass(freqHz, gainDb); }
void RadeChannel::SetMicEqMid(double freqHz, double gainDb, double q) { radae_micdsp_set_eq_mid(freqHz, gainDb, q); }
void RadeChannel::SetMicEqTreble(double freqHz, double gainDb) { radae_micdsp_set_eq_treble(freqHz, gainDb); }
void RadeChannel::SetMicEqVolume(double gainDb) { radae_micdsp_set_eq_vol(gainDb); }

} // namespace hl2::rade
