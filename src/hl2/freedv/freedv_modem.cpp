#include "hl2/freedv/freedv_modem.hpp"

#include "hl2/freedv/freedv_resampler.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>

#include "codec2_fifo.h"
#include "freedv_api.h"

namespace hl2::freedv {

namespace {

int ToFreedvApiMode(Mode mode) {
    switch (mode) {
        case Mode::Voice1600: return FREEDV_MODE_1600;
    }
    return FREEDV_MODE_1600;
}

// Shared PCM convention across encoder and decoder, both directions: float
// -> short scales by 32767 (clamped to the full short range), short ->
// float divides by 32768 - matches the codec2/FreeDV ecosystem's own
// convention (its demo tools use the same asymmetric scale/unscale pair).
void FloatToShort(std::span<const float> in, std::vector<short>& out) {
    out.resize(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        float scaled = in[i] * 32767.0f;
        out[i] = static_cast<short>(std::clamp(scaled, -32768.0f, 32767.0f));
    }
}

void ShortToFloat(const short* in, int count, std::vector<float>& scratch) {
    scratch.resize(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        scratch[static_cast<size_t>(i)] = static_cast<float>(in[i]) / 32768.0f;
    }
}

} // namespace

// ---------------------------------------------------------------------
// FreeDvEncoder
// ---------------------------------------------------------------------

struct FreeDvEncoder::Impl {
    struct freedv* fdv = nullptr;
    Resampler rsIn;   // 48k speech -> 8k
    Resampler rsOut;  // 8k modem -> 48k
    struct FIFO* speechFifo = nullptr;

    int nSpeechSamples = 0;     // fixed input frame size for freedv_tx
    int nNomModemSamples = 0;   // fixed output size per freedv_tx call
    int modemRate = 0;
    int speechRate = 0;
    float gain = 1.0f;

    std::vector<short> speechInShort;
    std::vector<short> modemOutShort;
    std::vector<float> f8Speech;
    std::vector<float> f8Modem;
    std::vector<short> writeScratch;

    uint64_t fifoOverflowCount = 0;

    explicit Impl(Mode mode)
        : rsIn(48000, 8000), rsOut(8000, 48000) {
        fdv = freedv_open(ToFreedvApiMode(mode));
        if (!fdv) throw std::runtime_error("hl2::freedv::FreeDvEncoder: freedv_open failed");

        nSpeechSamples = freedv_get_n_speech_samples(fdv);
        nNomModemSamples = freedv_get_n_nom_modem_samples(fdv);
        modemRate = freedv_get_modem_sample_rate(fdv);
        speechRate = freedv_get_speech_sample_rate(fdv);

        speechInShort.resize(static_cast<size_t>(nSpeechSamples));
        modemOutShort.resize(static_cast<size_t>(nNomModemSamples));

        // Generous headroom (4x one frame) - see freedv_modem.hpp's own
        // remarks on why Process() must tolerate arbitrary caller block
        // sizes; this just needs to hold a few frames' worth between calls.
        speechFifo = codec2_fifo_create(nSpeechSamples * 4);
    }

    ~Impl() {
        if (speechFifo) codec2_fifo_destroy(speechFifo);
        if (fdv) freedv_close(fdv);
    }
};

FreeDvEncoder::FreeDvEncoder(Mode mode) : _impl(std::make_unique<Impl>(mode)) {}
FreeDvEncoder::~FreeDvEncoder() = default;

void FreeDvEncoder::Process(std::span<const float> speech48k, std::vector<float>& out) {
    if (speech48k.empty()) return;
    auto& impl = *_impl;

    impl.f8Speech.clear();
    impl.rsIn.Process(speech48k, impl.f8Speech);
    if (impl.f8Speech.empty()) return;

    FloatToShort(impl.f8Speech, impl.writeScratch);
    if (codec2_fifo_write(impl.speechFifo, impl.writeScratch.data(), static_cast<int>(impl.writeScratch.size())) != 0) {
        ++impl.fifoOverflowCount;
        Reset();
        return;
    }

    while (codec2_fifo_used(impl.speechFifo) >= impl.nSpeechSamples) {
        codec2_fifo_read(impl.speechFifo, impl.speechInShort.data(), impl.nSpeechSamples);
        freedv_tx(impl.fdv, impl.modemOutShort.data(), impl.speechInShort.data());

        impl.f8Modem.clear();
        ShortToFloat(impl.modemOutShort.data(), impl.nNomModemSamples, impl.f8Modem);
        if (impl.gain != 1.0f) {
            for (float& s : impl.f8Modem) s *= impl.gain;
        }
        impl.rsOut.Process(impl.f8Modem, out);
    }
}

void FreeDvEncoder::Reset() {
    auto& impl = *_impl;
    impl.rsIn.Reset();
    impl.rsOut.Reset();
    // codec2_fifo has no explicit clear/flush call - drain it manually.
    short discard[256];
    while (codec2_fifo_used(impl.speechFifo) > 0) {
        int n = std::min(codec2_fifo_used(impl.speechFifo), 256);
        codec2_fifo_read(impl.speechFifo, discard, n);
    }
}

void FreeDvEncoder::SetOutputGain(float linearGain) { _impl->gain = linearGain; }
int FreeDvEncoder::ModemSampleRate() const noexcept { return _impl->modemRate; }
int FreeDvEncoder::SpeechSampleRate() const noexcept { return _impl->speechRate; }

// ---------------------------------------------------------------------
// FreeDvDecoder
// ---------------------------------------------------------------------

struct FreeDvDecoder::Impl {
    struct freedv* fdv = nullptr;
    Resampler rsIn;   // 48k modem -> 8k
    Resampler rsOut;  // 8k speech -> 48k
    struct FIFO* modemFifo = nullptr;

    int nMaxModemSamples = 0;
    int nMaxSpeechSamples = 0;
    int modemRate = 0;
    int speechRate = 0;

    std::vector<short> demodInShort;
    std::vector<short> speechOutShort;
    std::vector<float> f8Modem;
    std::vector<float> f8Speech;
    std::vector<short> writeScratch;

    SyncStatus status;
    uint64_t fifoOverflowCount = 0;

    explicit Impl(Mode mode)
        : rsIn(48000, 8000), rsOut(8000, 48000) {
        fdv = freedv_open(ToFreedvApiMode(mode));
        if (!fdv) throw std::runtime_error("hl2::freedv::FreeDvDecoder: freedv_open failed");
        // Silence until the modem has a signal. codec2 1.3.0 turned this off
        // by default, which plays the raw receive audio instead.
        freedv_set_squelch_en(fdv, true);

        nMaxModemSamples = freedv_get_n_max_modem_samples(fdv);
        nMaxSpeechSamples = freedv_get_n_max_speech_samples(fdv);
        modemRate = freedv_get_modem_sample_rate(fdv);
        speechRate = freedv_get_speech_sample_rate(fdv);

        demodInShort.resize(static_cast<size_t>(nMaxModemSamples));
        speechOutShort.resize(static_cast<size_t>(nMaxSpeechSamples));

        // Generous headroom (4x max modem frame) - see FreeDvEncoder::Impl's
        // own remarks on why.
        modemFifo = codec2_fifo_create(nMaxModemSamples * 4);
    }

    ~Impl() {
        if (modemFifo) codec2_fifo_destroy(modemFifo);
        if (fdv) freedv_close(fdv);
    }
};

FreeDvDecoder::FreeDvDecoder(Mode mode) : _impl(std::make_unique<Impl>(mode)) {}
FreeDvDecoder::~FreeDvDecoder() = default;

void FreeDvDecoder::Process(std::span<const float> modem48k, std::vector<float>& out) {
    if (modem48k.empty()) return;
    auto& impl = *_impl;

    impl.f8Modem.clear();
    impl.rsIn.Process(modem48k, impl.f8Modem);
    if (impl.f8Modem.empty()) return;

    FloatToShort(impl.f8Modem, impl.writeScratch);
    if (codec2_fifo_write(impl.modemFifo, impl.writeScratch.data(), static_cast<int>(impl.writeScratch.size())) != 0) {
        ++impl.fifoOverflowCount;
        Reset();
        return;
    }

    for (;;) {
        // Re-queried every iteration - it changes with the modem's own
        // timing sync, per freedv_api.h's own remarks on freedv_nin().
        int nin = freedv_nin(impl.fdv);
        if (codec2_fifo_used(impl.modemFifo) < nin) break;

        codec2_fifo_read(impl.modemFifo, impl.demodInShort.data(), nin);
        int nout = freedv_rx(impl.fdv, impl.speechOutShort.data(), impl.demodInShort.data());
        if (nout > 0) {
            impl.f8Speech.clear();
            ShortToFloat(impl.speechOutShort.data(), nout, impl.f8Speech);
            impl.rsOut.Process(impl.f8Speech, out);
        }
    }

    int sync = 0;
    float snr = 0.0f;
    freedv_get_modem_stats(impl.fdv, &sync, &snr);
    impl.status.synced = (sync != 0);
    impl.status.snrDb = snr;
}

void FreeDvDecoder::Reset() {
    auto& impl = *_impl;
    impl.rsIn.Reset();
    impl.rsOut.Reset();
    short discard[256];
    while (codec2_fifo_used(impl.modemFifo) > 0) {
        int n = std::min(codec2_fifo_used(impl.modemFifo), 256);
        codec2_fifo_read(impl.modemFifo, discard, n);
    }
    impl.status = SyncStatus{};
}

SyncStatus FreeDvDecoder::Status() const { return _impl->status; }

} // namespace hl2::freedv
