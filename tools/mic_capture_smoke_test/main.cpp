// Real-microphone smoke test for hl2::audio::WasapiCapture - NO radio, NO
// network, NO TX, ever. Captures from the current Windows default
// communications microphone, resamples to a target rate, and reports
// per-second chunk counts + RMS level to prove the whole capture ->
// resample -> chunk pipeline is genuinely alive against real hardware.
// Follows this project's own safe "RF-free real hardware I/O only" discipline
// (real mic input is fine to test freely; nothing here ever transmits).
//
// Usage: mic_capture_smoke_test.exe [seconds-to-run, default 10]

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

#include "hl2/audio/wasapi_capture.hpp"

using namespace hl2::audio;

int main(int argc, char** argv) {
    int runSeconds = argc > 1 ? std::atoi(argv[1]) : 10;

    constexpr int TargetSampleRate = 48000;
    constexpr size_t ChunkSize = 64; // matches TxChannel's own real bufferSize

    std::atomic<uint64_t> chunkCount{0};
    std::atomic<uint64_t> sampleCount{0};
    std::atomic<double> sumSquares{0.0};

    std::printf("Opening microphone capture (WASAPI, default communications device)...\n");

    WasapiCapture capture(TargetSampleRate, ChunkSize, [&](std::span<const float> chunk) {
        chunkCount++;
        sampleCount += chunk.size();
        double sq = 0.0;
        for (float s : chunk) sq += static_cast<double>(s) * static_cast<double>(s);
        sumSquares = sumSquares.load() + sq;
    });

    std::printf("Capturing from: %s\n", capture.DeviceName().c_str());
    std::printf("Speak into the mic to see the RMS level move. Running for %d second(s)...\n", runSeconds);

    for (int t = 1; t <= runSeconds; t++) {
        std::this_thread::sleep_for(std::chrono::seconds(1));

        uint64_t chunks = chunkCount.load();
        uint64_t samples = sampleCount.load();
        double sumSq = sumSquares.exchange(0.0);
        double rms = samples > 0 ? std::sqrt(sumSq / static_cast<double>(ChunkSize) / static_cast<double>(std::max<uint64_t>(1, chunks))) : 0.0;
        double dbfs = rms > 0.0 ? 20.0 * std::log10(rms) : -999.0;

        std::printf("  t=%ds  chunks=%llu  samples=%llu  rms=%.4f (%.1f dBFS)\n",
            t, static_cast<unsigned long long>(chunks), static_cast<unsigned long long>(samples), rms, dbfs);
    }

    std::printf("Done. Received %llu chunks, %llu total samples over %ds.\n",
        static_cast<unsigned long long>(chunkCount.load()), static_cast<unsigned long long>(sampleCount.load()), runSeconds);

    return 0;
}
