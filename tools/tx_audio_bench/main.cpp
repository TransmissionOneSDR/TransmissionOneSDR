// Real end-to-end TX audio bench: real microphone -> WasapiCapture ->
// TxChannel (real WDSP TXA processing) -> stats. NO radio, NO network, NO
// PTT, ever - follows this project's own "no
// radio, no live RF, ever" discipline exactly, and exists for the same
// reason: proving the mic-capture-to-DSP pipeline is healthy using only
// safe, RF-free real hardware I/O, before this project ever gets a real
// TxFrameSender/RadioSession wired up to it.
//
// This is also the first genuine proof that this project's TxChannel -
// which deliberately never treats WDSP's fexchange2 error -2 as fatal
// (see TxChannel::Process's own remarks, carrying forward the
// 2026-08-01 TX audio "wobble" fix) - behaves correctly against
// REAL, imperfectly-timed microphone input, not just synthetic buffers.
//
// Usage: tx_audio_bench.exe [seconds-to-run, default 20]

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

#include "hl2/audio/wasapi_capture.hpp"
#include "hl2/wdsp/wdsp_tx_channel.hpp"

using namespace hl2::audio;
using namespace hl2::wdsp;

int main(int argc, char** argv) {
    int runSeconds = argc > 1 ? std::atoi(argv[1]) : 20;

    constexpr int SampleRate = 48000;
    constexpr int BufferSize = 64;
    constexpr int DspSize = 4096;  // deliberately separate from BufferSize

    // Real cost found running this tool for the first time (2026-08-01):
    // without this, WDSP pays a genuine ~60-90s uncached FFTW_PATIENT
    // wisdom-measurement cost the first time TxChannel's construction
    // requests a DspSize=4096 transform this process has never asked for
    // before (see LoadOrCreateWisdom's own remarks - hl2_tests.exe primes
    // this via its own WisdomPreloader fixture; standalone tools each
    // need to do it themselves). Uses the same on-disk cache directory as
    // hl2_tests.exe, so a prior test run (or a prior run of this tool)
    // makes every subsequent run instant.
    std::printf("Priming FFTW wisdom cache (first run may take up to a minute)...\n");
    LoadOrCreateWisdom(WDSP_WISDOM_DIR);

    TxChannel tx(/*channel=*/0, SampleRate, BufferSize, DspSize);
    tx.SetMode(TxMode::Usb);
    tx.SetFilterBandwidth(150.0, 2850.0);

    std::atomic<uint64_t> chunkCount{0};
    std::atomic<uint64_t> sampleCount{0};

    std::printf("Opening microphone capture (WASAPI, default communications device)...\n");

    WasapiCapture capture(SampleRate, static_cast<size_t>(BufferSize), [&](std::span<const float> chunk) {
        auto out = tx.Process(chunk); // real WDSP TXA processing, never treats error -2 as fatal
        chunkCount++;
        sampleCount += out.I.size();
    });

    std::printf("Capturing from: %s\n", capture.DeviceName().c_str());
    std::printf("Running real TX DSP chain for %d second(s)... (no radio, no network, no PTT, ever)\n", runSeconds);

    auto start = std::chrono::steady_clock::now();
    for (int t = 1; t <= runSeconds; t++) {
        std::this_thread::sleep_for(std::chrono::seconds(1));

        auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        uint64_t samples = sampleCount.load();
        double producedAudio = static_cast<double>(samples) / SampleRate;
        double micAv = tx.GetMeter(TxaMeterType::MicAv);
        double alcAv = tx.GetMeter(TxaMeterType::AlcAv);
        double outAv = tx.GetMeter(TxaMeterType::OutAv);

        std::printf(
            "  t=%ds  chunks=%llu  meters: mic=%.1f alc=%.1f out=%.1f  RATE: producedAudio=%.2fs realElapsed=%.2fs ratio=%.3fx\n",
            t, static_cast<unsigned long long>(chunkCount.load()), micAv, alcAv, outAv,
            producedAudio, elapsed, elapsed > 0 ? producedAudio / elapsed : 0.0);
    }

    std::printf("Done. Processed %llu chunks, %llu total samples over %ds.\n",
        static_cast<unsigned long long>(chunkCount.load()), static_cast<unsigned long long>(sampleCount.load()), runSeconds);

    return 0;
}
