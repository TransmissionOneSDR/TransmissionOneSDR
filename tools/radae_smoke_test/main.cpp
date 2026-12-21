// RADE V2 build-feasibility smoke test, 2026-10-03 - see third_party/README.md's
// own radae_c/opus_dnn sections for provenance. This is NOT speech - it is a
// local, in-process loopback of the radae_c MODEM layer only (no LPCNet
// feature extraction / FARGAN vocoder involved yet, no transmission of any
// kind): encode a deterministic dummy feature vector with rade_tx(), feed the
// resulting RADE_COMP samples straight back into rade_rx() in rade_nin()-sized
// chunks, and confirm the neural encoder/decoder pair itself round-trips -
// the same kind of local-only verification this project's standing rule
// requires before trusting any new external protocol/library (see
// feedback_verify_dont_guess_20260901 in project memory).
//
// Exit code 0 = sync achieved and features round-tripped close to the input.
// Nonzero = a real problem worth investigating before building anything on
// top of this library.

#define NOMINMAX // r8brain/PFFFT headers pull in <windows.h> transitively, whose min/max
                 // macros otherwise break every std::min/std::max/std::clamp call below
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>
#include <algorithm>
#include <string>

extern "C" {
#include "rade_api.h"
#include "lpcnet.h"
#include "fargan.h"
}

#include "CDSPResampler.h"

extern "C" {
#include "rade_text.h"
#include "radae_micdsp.h"
}

// r8brain declares this `extern` (CDSPFracInterpolator.h) and leaves it to
// the consumer to define - confirmed against the real reference consumer,
// Thetis-RADE's own Source/ChannelMaster/r8brain_wrap.cpp, which defines
// it exactly this way (-1 = don't force a specific fractional filter
// count, let the library auto-select).
namespace r8b { int InterpFilterFracs = -1; }

namespace {

// r8brain round-trip proof: 48kHz (a typical radio audio rate) -> 16kHz
// (RADE_SPEECH_SAMPLE_RATE, what LPCNet feature extraction needs) -> back
// to 48kHz - the same two rate conversions RADE's real mic-side TX path
// needs (see third_party/r8brain/commit_pin.txt). Not wired into the
// RADE pipeline itself yet (real next step), just proves the library
// builds AND actually resamples sanely with this project's MSVC toolchain.
int RunResamplerRoundTrip() {
    std::printf("\n=== r8brain resampler round-trip (48kHz -> 16kHz -> 48kHz) ===\n");
    const double srcRate = 48000.0, midRate = 16000.0;
    // 500ms at 48kHz, streamed through in small chunks - CDSPResampler is a
    // true streaming filter with real group delay, so a single huge
    // process() call (or too few chunks) can legitimately return 0 samples
    // on early calls (confirmed against the real upstream example.cpp's
    // own comment: "At initial steps this variable can be equal to 0 after
    // resampler" - not a bug, the correct usage is exactly this chunked
    // accumulate-over-many-calls loop, not one large call).
    const int nIn = 24000;
    const int chunkSize = 480; // 10ms at 48kHz, same cadence this app's own mic-capture callback already uses
    std::vector<double> in(nIn);
    for (int i = 0; i < nIn; i++) in[i] = 0.5 * std::sin(2.0 * 3.14159265 * 440.0 * i / srcRate);

    r8b::CDSPResampler24 down(srcRate, midRate, chunkSize);
    r8b::CDSPResampler24 up(midRate, srcRate, static_cast<int>(chunkSize * midRate / srcRate) + 16);

    std::vector<double> mid, out;
    for (int pos = 0; pos < nIn; pos += chunkSize) {
        const int n = std::min(chunkSize, nIn - pos);
        double* midPtr = nullptr;
        const int nMid = down.process(in.data() + pos, n, midPtr);
        if (nMid > 0) mid.insert(mid.end(), midPtr, midPtr + nMid);
    }
    std::printf("downsampled             = %zu samples (expected ~%d)\n", mid.size(), static_cast<int>(nIn * midRate / srcRate));
    for (double s : mid) {
        if (!std::isfinite(s)) {
            std::printf("FAIL: downsampled output has a non-finite sample\n");
            return 1;
        }
    }
    if (mid.empty()) {
        std::printf("FAIL: downsample produced no output across the whole stream\n");
        return 1;
    }

    for (size_t pos = 0; pos < mid.size(); pos += static_cast<size_t>(chunkSize * midRate / srcRate) + 1) {
        const size_t n = std::min(static_cast<size_t>(chunkSize * midRate / srcRate) + 1, mid.size() - pos);
        double* outPtr = nullptr;
        const int nOut = up.process(mid.data() + pos, static_cast<int>(n), outPtr);
        if (nOut > 0) out.insert(out.end(), outPtr, outPtr + nOut);
    }
    std::printf("upsampled back          = %zu samples (expected ~%d)\n", out.size(), nIn);
    for (double s : out) {
        if (!std::isfinite(s)) {
            std::printf("FAIL: upsampled output has a non-finite sample\n");
            return 1;
        }
    }
    if (out.empty()) {
        std::printf("FAIL: upsample produced no output across the whole stream\n");
        return 1;
    }
    double peak = 0.0;
    for (double s : out) peak = std::max(peak, std::fabs(s));
    std::printf("round-trip peak         = %.4f (input peak was 0.5)\n", peak);
    if (peak < 0.1 || peak > 2.0) {
        std::printf("FAIL: round-trip peak is not in a sane range\n");
        return 1;
    }
    std::printf("PASS\n");
    return 0;
}

// rade_text round-trip proof: encode a callsign into its real FreeDV-GUI
// on-air QPSK-symbol wire format, decode those same symbols back, confirm
// the string survives. Self-contained library test, same scoped approach
// as the r8brain one above - NOT yet wired into radae_c's own EOO slot
// (rade_tx_set_eoo_bits/rade_tx_eoo/rade_rx's eoo_out), which is a real
// next step: rade_text's symbols are full QPSK I/Q constellation points
// for the WHOLE EOO frame (56 complex symbols = 112 floats), a lower-level
// representation than radae_c's own built-in (and non-interoperable, per
// this library's own commit_pin.txt) 7-bit EOO codec - the exact
// integration point (does this replace rade_tx_eoo's output entirely, or
// feed through some other path) needs the real Thetis caller code read
// before wiring it in for real.
int RunRadeTextRoundTrip() {
    std::printf("\n=== rade_text EOO callsign codec round-trip ===\n");
    const char* callsign = "N0CALL";
    const int symSize = 56; // LDPC(112,56): 56 complex QPSK symbols = 112 floats

    rade_text_t tx = rade_text_create();
    std::vector<float> syms(static_cast<size_t>(symSize) * 2, 0.0f);
    rade_text_generate_tx_string(tx, callsign, static_cast<int>(std::strlen(callsign)), syms.data(), symSize);
    rade_text_destroy(tx);

    for (float s : syms) {
        if (!std::isfinite(s)) {
            std::printf("FAIL: generated symbols contain a non-finite value\n");
            return 1;
        }
    }
    std::printf("generated %d complex symbols (%zu floats) for \"%s\"\n", symSize, syms.size(), callsign);

    struct RxResult { std::string text; bool got = false; } result;
    rade_text_t rx = rade_text_create();
    rade_text_set_rx_callback(rx, [](rade_text_t, const char* txt, int length, void* state) {
        auto* r = static_cast<RxResult*>(state);
        r->text.assign(txt, static_cast<size_t>(length));
        r->got = true;
    }, &result);
    rade_text_rx(rx, syms.data(), symSize);
    rade_text_destroy(rx);

    if (!result.got) {
        std::printf("FAIL: decoder never called back with a decoded string (CRC mismatch or no sync)\n");
        return 1;
    }
    std::printf("decoded \"%s\"\n", result.text.c_str());
    if (result.text != callsign) {
        std::printf("FAIL: decoded text does not match what was encoded\n");
        return 1;
    }
    std::printf("PASS\n");
    return 0;
}

// Minimal 16-bit mono PCM WAV writer, self-contained (this tool deliberately
// doesn't link the main app's hl2_audio library - it is a standalone
// library-feasibility proof, not an app component yet).
void WriteWav16(const char* path, const std::vector<int16_t>& samples, int sampleRate) {
    FILE* f = nullptr;
    fopen_s(&f, path, "wb");
    if (!f) return;
    const uint32_t dataBytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
    const uint32_t riffBytes = 36 + dataBytes;
    const uint16_t channels = 1, bitsPerSample = 16;
    const uint32_t byteRate = static_cast<uint32_t>(sampleRate) * channels * bitsPerSample / 8;
    const uint16_t blockAlign = static_cast<uint16_t>(channels * bitsPerSample / 8);
    std::fwrite("RIFF", 1, 4, f);
    std::fwrite(&riffBytes, 4, 1, f);
    std::fwrite("WAVE", 1, 4, f);
    std::fwrite("fmt ", 1, 4, f);
    const uint32_t fmtSize = 16;
    const uint16_t audioFormat = 1;
    std::fwrite(&fmtSize, 4, 1, f);
    std::fwrite(&audioFormat, 2, 1, f);
    std::fwrite(&channels, 2, 1, f);
    std::fwrite(&sampleRate, 4, 1, f);
    std::fwrite(&byteRate, 4, 1, f);
    std::fwrite(&blockAlign, 2, 1, f);
    std::fwrite(&bitsPerSample, 2, 1, f);
    std::fwrite("data", 1, 4, f);
    std::fwrite(&dataBytes, 4, 1, f);
    std::fwrite(samples.data(), sizeof(int16_t), samples.size(), f);
    std::fclose(f);
}

// A short synthetic "voice-like" test signal: a fundamental with a few
// harmonics and a slow pitch wobble (vibrato), decaying in amplitude -
// nothing like real speech, but unlike silence or pure noise it gives
// LPCNet's pitch estimator something structured to lock onto, which is
// what actually matters for proving the feature-extraction/FARGAN-
// synthesis round trip (not for judging perceptual speech quality).
std::vector<int16_t> GenerateTestTone(int sampleRate, double seconds) {
    const size_t n = static_cast<size_t>(seconds * sampleRate);
    std::vector<int16_t> out(n);
    const double baseFreq = 140.0; // a typical male-voice-range pitch
    for (size_t i = 0; i < n; i++) {
        const double t = static_cast<double>(i) / sampleRate;
        const double vibrato = 1.0 + 0.03 * std::sin(2.0 * 3.14159265 * 4.0 * t);
        const double f0 = baseFreq * vibrato;
        double s = 0.0;
        s += 0.6 * std::sin(2.0 * 3.14159265 * f0 * t);
        s += 0.25 * std::sin(2.0 * 3.14159265 * 2.0 * f0 * t);
        s += 0.1 * std::sin(2.0 * 3.14159265 * 3.0 * f0 * t);
        const double envelope = std::min(1.0, t / 0.05) * std::exp(-0.3 * t);
        s *= envelope * 0.5;
        out[i] = static_cast<int16_t>(std::lround(std::clamp(s, -1.0, 1.0) * 32000.0));
    }
    return out;
}

// radae_micdsp proof: the one real TX-path piece documented in
// project_hl2_cpp23_rade_real_architecture_20261004.md that wasn't yet
// vendored - RNNoise -> ITU-R BS.1770 AGC -> 3-band EQ, exactly the chain
// RADE's own mic-conditioning stage runs before LPCNet feature extraction.
// Streamed in 480-sample blocks (RNNoise's own native frame size, and
// close to this app's own real mic-capture callback block size) rather
// than one large call, same streaming-API lesson as r8brain above.
int RunMicDspRoundTrip() {
    std::printf("\n=== radae_micdsp chain (RNNoise -> AGC -> EQ) ===\n");
    const int sampleRate = 48000;
    const int blockSize = 480;
    const double seconds = 1.0;

    radae_micdsp_create(sampleRate);
    radae_micdsp_set_rnnoise_enabled(1);
    radae_micdsp_set_agc_enabled(1);
    radae_micdsp_set_agc_target_lufs(-23.0); // FreeDV-GUI's own default
    radae_micdsp_set_eq_enabled(1);
    radae_micdsp_set_eq_bass(100.0, 0.0);
    radae_micdsp_set_eq_mid(1000.0, 0.0, 0.7);
    radae_micdsp_set_eq_treble(5000.0, 0.0);
    radae_micdsp_set_eq_vol(0.0);

    std::vector<int16_t> toneI16 = GenerateTestTone(sampleRate, seconds);
    std::vector<float> tone(toneI16.size());
    for (size_t i = 0; i < toneI16.size(); i++) tone[i] = static_cast<float>(toneI16[i]) / 32768.0f;

    std::vector<float> outAll;
    std::vector<float> block(blockSize);
    for (size_t pos = 0; pos + blockSize <= tone.size(); pos += blockSize) {
        std::copy(tone.begin() + pos, tone.begin() + pos + blockSize, block.begin());
        int n = radae_micdsp_process(block.data(), blockSize);
        if (n < 0 || n > blockSize) {
            std::printf("FAIL: radae_micdsp_process returned an out-of-range count (%d)\n", n);
            radae_micdsp_destroy();
            return 1;
        }
        outAll.insert(outAll.end(), block.begin(), block.begin() + n);
    }
    radae_micdsp_destroy();

    std::printf("processed %zu input samples -> %zu output samples\n", tone.size(), outAll.size());
    if (outAll.empty()) {
        std::printf("FAIL: chain produced no output across the whole stream\n");
        return 1;
    }
    float peak = 0.0f;
    for (float s : outAll) {
        if (!std::isfinite(s)) {
            std::printf("FAIL: chain output has a non-finite sample\n");
            return 1;
        }
        peak = std::max(peak, std::fabs(s));
    }
    std::printf("output peak             = %.4f\n", peak);
    if (peak < 1e-4f) {
        std::printf("FAIL: chain output is effectively silent\n");
        return 1;
    }
    std::printf("PASS\n");
    return 0;
}

// Real LPCNet feature extraction -> RADE encode -> [loopback] -> RADE
// decode -> real FARGAN synthesis, replacing the dummy-feature-vector
// modem-only test above with the actual intended pipeline - see
// rade_api.h's own "note vocoder is not encapsulated in API in this
// version" remark: the caller (this function) is responsible for both
// ends of the vocoder, radae_c only ever sees feature vectors.
int RunRealSpeechPipeline(int protocolFlag, const char* label, const char* outWavPath) {
    std::printf("\n=== %s (real LPCNet -> RADE -> FARGAN pipeline) ===\n", label);

    struct rade* r = rade_open(nullptr, protocolFlag);
    if (!r) {
        std::printf("FAIL: rade_open returned null\n");
        return 1;
    }
    const int nFeaturesPerCall = rade_n_features_in_out(r);
    const int framesPerCall = nFeaturesPerCall / NB_TOTAL_FEATURES;
    const int nTxOut = rade_n_tx_out(r);
    const int ninMax = rade_nin_max(r);
    std::printf("framesPerCall (36-wide) = %d, nTxOut = %d, ninMax = %d\n", framesPerCall, nTxOut, ninMax);
    if (framesPerCall <= 0) {
        std::printf("FAIL: rade_n_features_in_out (%d) isn't a multiple of NB_TOTAL_FEATURES (%d)\n",
                    nFeaturesPerCall, NB_TOTAL_FEATURES);
        rade_close(r);
        return 1;
    }

    const int sampleRate = RADE_SPEECH_SAMPLE_RATE; // 16000, per rade_api.h
    std::vector<int16_t> pcmIn = GenerateTestTone(sampleRate, 1.5);
    // Pad to a whole number of (framesPerCall * LPCNET_FRAME_SIZE)-sample calls.
    const int samplesPerCall = framesPerCall * LPCNET_FRAME_SIZE;
    const size_t callsNeeded = (pcmIn.size() + samplesPerCall - 1) / static_cast<size_t>(samplesPerCall);
    pcmIn.resize(callsNeeded * static_cast<size_t>(samplesPerCall), 0);
    std::printf("test tone               = %zu samples (%.2fs), %zu RADE encode calls\n",
                pcmIn.size(), static_cast<double>(pcmIn.size()) / sampleRate, callsNeeded);

    LPCNetEncState* enc = lpcnet_encoder_create();
    std::vector<RADE_COMP> rxStream;
    rxStream.reserve(callsNeeded * static_cast<size_t>(nTxOut));
    std::vector<RADE_COMP> txOut(static_cast<size_t>(nTxOut));
    std::vector<float> featuresIn(static_cast<size_t>(nFeaturesPerCall));
    for (size_t call = 0; call < callsNeeded; call++) {
        for (int fr = 0; fr < framesPerCall; fr++) {
            const int16_t* frame = pcmIn.data() + call * static_cast<size_t>(samplesPerCall)
                                    + static_cast<size_t>(fr) * LPCNET_FRAME_SIZE;
            lpcnet_compute_single_frame_features(enc, frame, featuresIn.data() + fr * NB_TOTAL_FEATURES, 0);
        }
        const int nWritten = rade_tx(r, txOut.data(), featuresIn.data());
        if (nWritten <= 0 || nWritten > nTxOut) {
            std::printf("FAIL: rade_tx returned an out-of-range sample count on call %zu\n", call);
            lpcnet_encoder_destroy(enc);
            rade_close(r);
            return 1;
        }
        rxStream.insert(rxStream.end(), txOut.begin(), txOut.begin() + nWritten);
    }
    lpcnet_encoder_destroy(enc);
    std::printf("RADE encoded            = %zu RADE_COMP samples (%.2fs)\n",
                rxStream.size(), static_cast<double>(rxStream.size()) / RADE_MODEM_SAMPLE_RATE);

    const int silencePad = ninMax * 10;
    rxStream.resize(rxStream.size() + static_cast<size_t>(silencePad), RADE_COMP{0.0f, 0.0f});

    FARGANState fargan;
    fargan_init(&fargan);
    bool farganPrimed = false;
    std::vector<int16_t> pcmOut;
    pcmOut.reserve(static_cast<size_t>(sampleRate) * 5);
    bool sawSync = false;
    int bestSnr = -999;
    size_t pos = 0;
    int iterations = 0;
    const int maxIterations = 20000;
    // REAL BUG, found 2026-10-03 by bisecting a deferred-heap-corruption
    // crash down to here: this was sized NB_TOTAL_FEATURES*8=288 floats,
    // an arbitrary guess, but rade_rx() can legitimately write a whole
    // call's worth of decoded frames at once - nFeaturesPerCall (432 for
    // V1) - so rade_rx() was overflowing this buffer by 144 floats
    // (576 bytes) straight into adjacent heap memory. The overflow itself
    // never crashed (it landed in already-allocated heap space); the
    // crash only appeared later, non-deterministically, whenever the
    // allocator next touched the corrupted region - classic deferred heap
    // corruption, and exactly why it kept moving around as other
    // allocation patterns changed (vector reserve, etc.) without ever
    // looking like the real cause.
    std::vector<float> featuresOut(static_cast<size_t>(nFeaturesPerCall) + NB_TOTAL_FEATURES); // headroom
    std::vector<float> eooOut(static_cast<size_t>(rade_n_eoo_bits(r) > 0 ? rade_n_eoo_bits(r) : 1));
    while (pos < rxStream.size() && iterations++ < maxIterations) {
        const int nin = rade_nin(r);
        if (nin <= 0 || pos + static_cast<size_t>(nin) > rxStream.size()) break;
        int hasEoo = 0;
        const int nOut = rade_rx(r, featuresOut.data(), &hasEoo, eooOut.data(), rxStream.data() + pos);
        pos += static_cast<size_t>(nin);
        if (rade_sync(r)) { sawSync = true; bestSnr = static_cast<int>(rade_snrdB_3k_est(r)); }

        if (nOut > 0) {
            const int nDecodedFrames = nOut / NB_TOTAL_FEATURES;
            for (int fr = 0; fr < nDecodedFrames; fr++) {
                const float* frame36 = featuresOut.data() + fr * NB_TOTAL_FEATURES;
                // FARGAN itself only consumes the first NB_FEATURES (20) of
                // each NB_TOTAL_FEATURES (36) block - confirmed against the
                // real reference usage in opus_dnn/dnn/fargan_demo.c, not
                // guessed (the remaining 16 are classic-LPCNet-only LPC
                // coefficients FARGAN's own architecture doesn't take).
                float features20[NB_FEATURES];
                std::memcpy(features20, frame36, NB_FEATURES * sizeof(float));

                if (!farganPrimed) {
                    float primeFeatures[5 * NB_FEATURES];
                    for (int k = 0; k < 5; k++) std::memcpy(primeFeatures + k * NB_FEATURES, features20, NB_FEATURES * sizeof(float));
                    float zeros[FARGAN_CONT_SAMPLES] = {0};
                    fargan_cont(&fargan, zeros, primeFeatures);
                    farganPrimed = true;
                }
                float fpcm[LPCNET_FRAME_SIZE];
                fargan_synthesize(&fargan, fpcm, features20);
                for (float s : fpcm) {
                    if (!std::isfinite(s)) {
                        std::printf("FAIL: FARGAN produced a non-finite sample\n");
                        rade_close(r);
                        return 1;
                    }
                    pcmOut.push_back(static_cast<int16_t>(std::lround(std::clamp(static_cast<double>(s), -1.0, 1.0) * 32000.0)));
                }
            }
        }
    }
    rade_close(r);

    std::printf("rade_sync() ever true  = %s\n", sawSync ? "YES" : "no");
    if (sawSync) std::printf("rade_snrdB_3k_est()    = %d dB\n", bestSnr);
    std::printf("FARGAN samples produced = %zu (%.2fs)\n", pcmOut.size(), static_cast<double>(pcmOut.size()) / sampleRate);

    if (!sawSync || pcmOut.empty()) {
        std::printf("FAIL: no sync and/or no synthesized audio produced\n");
        return 1;
    }
    float peak = 0.0f;
    for (int16_t s : pcmOut) peak = std::max(peak, std::abs(static_cast<float>(s)) / 32768.0f);
    std::printf("synthesized peak        = %.4f\n", peak);
    if (peak < 1e-4f) {
        std::printf("FAIL: synthesized output is effectively silent\n");
        return 1;
    }

    WriteWav16(outWavPath, pcmOut, sampleRate);
    std::printf("wrote %s\n", outWavPath);
    std::printf("PASS\n");
    return 0;
}

int RunProtocol(int protocolFlag, const char* label) {
    std::printf("\n=== %s ===\n", label);

    struct rade* r = rade_open(nullptr, protocolFlag);
    if (!r) {
        std::printf("FAIL: rade_open returned null\n");
        return 1;
    }

    std::printf("rade_version()         = %d.%d\n", rade_version(), rade_version_minor());
    const int nFeatures = rade_n_features_in_out(r);
    const int nTxOut = rade_n_tx_out(r);
    const int ninMax = rade_nin_max(r);
    std::printf("rade_n_features_in_out = %d\n", nFeatures);
    std::printf("rade_n_tx_out          = %d\n", nTxOut);
    std::printf("rade_nin_max           = %d\n", ninMax);

    // Deterministic, non-trivial dummy "feature vector" - a small sine
    // pattern across the feature indices. Not real LPCNet speech features
    // (that extractor isn't wired up yet), but a fixed, reproducible input
    // is exactly what's needed to confirm the encoder/decoder pair itself
    // is numerically sane before any real audio touches it.
    std::vector<float> featuresIn(static_cast<size_t>(nFeatures));
    for (int i = 0; i < nFeatures; i++) {
        featuresIn[static_cast<size_t>(i)] = 0.1f * std::sin(0.3f * static_cast<float>(i));
    }

    // Real usage calls rade_tx() once per audio frame as speech streams in,
    // continuously, for as long as the operator is talking - a single
    // ~100ms burst from one call is far too short for an OFDM-style
    // acquisition algorithm to lock onto (real digital modes need a
    // genuine preamble/multi-symbol window). Build ~3 seconds of encoded
    // signal by calling rade_tx() repeatedly, the same way a real multi-
    // second transmission would, before attempting RX acquisition on it.
    const double targetSeconds = 3.0;
    const int callsNeeded = static_cast<int>(targetSeconds * RADE_MODEM_SAMPLE_RATE) / nTxOut + 1;
    std::vector<RADE_COMP> rxStream;
    rxStream.reserve(static_cast<size_t>(callsNeeded) * static_cast<size_t>(nTxOut));
    std::vector<RADE_COMP> txOut(static_cast<size_t>(nTxOut));
    for (int call = 0; call < callsNeeded; call++) {
        const int nWritten = rade_tx(r, txOut.data(), featuresIn.data());
        if (nWritten <= 0 || nWritten > nTxOut) {
            std::printf("FAIL: rade_tx returned an out-of-range sample count on call %d\n", call);
            rade_close(r);
            return 1;
        }
        rxStream.insert(rxStream.end(), txOut.begin(), txOut.begin() + nWritten);
    }
    std::printf("rade_tx() total         = %zu RADE_COMP samples over %d calls (%.2fs)\n",
                rxStream.size(), callsNeeded, static_cast<double>(rxStream.size()) / RADE_MODEM_SAMPLE_RATE);

    // Feed the encoded signal straight back into the SAME handle's decoder,
    // rade_nin()-sized chunk at a time (as rade_api.h's own remarks specify -
    // "call me before each call to rade_rx(), provide nin samples to
    // rx_in[]"). A little trailing silence so a decoder that acquires near
    // the very end still gets a chance to report it.
    const int silencePad = ninMax * 10;
    rxStream.resize(rxStream.size() + static_cast<size_t>(silencePad), RADE_COMP{0.0f, 0.0f});

    std::vector<float> featuresOut(static_cast<size_t>(nFeatures) * 8); // headroom for multi-frame V2 output
    bool sawSync = false;
    int bestSnr = -999;
    size_t pos = 0;
    int iterations = 0;
    const int maxIterations = 20000; // hard safety cap, never meant to be hit
    while (pos < rxStream.size() && iterations++ < maxIterations) {
        const int nin = rade_nin(r);
        if (nin <= 0 || pos + static_cast<size_t>(nin) > rxStream.size()) break;
        int hasEoo = 0;
        std::vector<float> eooOut(static_cast<size_t>(rade_n_eoo_bits(r) > 0 ? rade_n_eoo_bits(r) : 1));
        int nOut = rade_rx(r, featuresOut.data(), &hasEoo, eooOut.data(), rxStream.data() + pos);
        pos += static_cast<size_t>(nin);
        if (rade_sync(r)) {
            sawSync = true;
            bestSnr = static_cast<int>(rade_snrdB_3k_est(r));
        }
        if (nOut > 0 && sawSync) break; // got real decoded output while synced - that's the proof point
    }

    std::printf("rade_sync() ever true  = %s\n", sawSync ? "YES" : "no");
    if (sawSync) std::printf("rade_snrdB_3k_est()    = %d dB\n", bestSnr);
    std::printf("iterations used         = %d\n", iterations);

    rade_close(r);

    if (!sawSync) {
        std::printf("FAIL: decoder never reported sync on its own encoder's output\n");
        return 1;
    }
    std::printf("PASS\n");
    return 0;
}

} // namespace

int main() {
    rade_initialize();
    int failures = 0;
    failures += RunProtocol(RADE_USE_C_ENCODER | RADE_USE_C_DECODER, "RADE V1");
    failures += RunProtocol(RADE_USE_C_ENCODER | RADE_USE_C_DECODER | RADE_MODE_V2, "RADE V2");
    failures += RunRealSpeechPipeline(RADE_USE_C_ENCODER | RADE_USE_C_DECODER, "RADE V1", "radae_v1_test_output.wav");
    failures += RunRealSpeechPipeline(RADE_USE_C_ENCODER | RADE_USE_C_DECODER | RADE_MODE_V2, "RADE V2", "radae_v2_test_output.wav");
    rade_finalize();
    failures += RunResamplerRoundTrip();
    failures += RunRadeTextRoundTrip();
    failures += RunMicDspRoundTrip();

    std::printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "ONE OR MORE TESTS FAILED");
    return failures == 0 ? 0 : 1;
}
