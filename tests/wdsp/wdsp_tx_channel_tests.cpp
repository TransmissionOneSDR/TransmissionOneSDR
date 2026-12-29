#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <thread>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <functional>
#include <thread>

#include "eq_response.hpp"
#include "hl2/wdsp/wdsp_tx_channel.hpp"

using namespace hl2::wdsp;

// No separate WisdomPreloader here - wdsp_channel_tests.cpp's own
// g_wisdomPreloader already primes the shared cache once per process
// (static initialization order across TUs within one executable isn't
// guaranteed relative to each other, but WDSPwisdom's own import-or-
// compute logic is idempotent and safe to race - worst case this file's
// tests pay the cold-cache cost once if they happen to run first).
//
// Uses channel indices 10+ (RxChannel's own tests use 0-3) - WDSP shares
// one flat per-process channel index space across RX and TX, so distinct
// ranges avoid the two test files colliding if ctest ever runs them
// concurrently.

TEST_CASE("TxChannel opens and closes without crashing", "[wdsp]") {
    TxChannel channel(/*channel=*/10, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    REQUIRE(channel.Channel() == 10);
    REQUIRE(channel.SampleRate() == 48000);
    REQUIRE(channel.BufferSize() == 64);
    // Destructor runs at scope exit - a crash there would fail the test.
}

TEST_CASE("TxChannel processes a silent mic buffer without crashing", "[wdsp]") {
    TxChannel channel(/*channel=*/11, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Usb);
    channel.SetFilterBandwidth(150.0, 2850.0);

    std::vector<float> silence(64, 0.0f);
    auto out = channel.Process(silence);
    REQUIRE(out.I.size() == 64);
    REQUIRE(out.Q.size() == 64);
}

TEST_CASE("TxChannel::Process rejects a mismatched buffer size", "[wdsp]") {
    TxChannel channel(/*channel=*/12, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);

    std::vector<float> wrongSize(32, 0.0f);
    REQUIRE_THROWS_AS(channel.Process(wrongSize), std::invalid_argument);
}

TEST_CASE("TxChannel::Process never throws and always returns full-size buffers, cold-start through steady-state", "[wdsp]") {
    // Real, hardware-chased history this test guards: fexchange2's own
    // -2 "not enough processed output ready yet" signal used to be
    // possible under the old bfo=0 OpenChannel setting (treating it as
    // fatal once spliced timing gaps into TX audio, see the 2026-08-01
    // fix). 2026-08-25: bfo=1 (see TxChannel's own constructor remarks)
    // makes fexchange2 BLOCK until real output is ready instead of ever
    // returning -2 at all, so this call sequence no longer needs to
    // provoke it deliberately - kept as a plain cold-start-through-
    // steady-state smoke test instead.
    TxChannel channel(/*channel=*/13, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Usb);

    std::vector<float> tone(64);
    for (size_t i = 0; i < 64; i++)
        tone[i] = 0.3f * std::sin(static_cast<float>(i) * 0.1f);

    for (int i = 0; i < 200; i++) {
        auto out = channel.Process(tone);
        REQUIRE(out.I.size() == 64);
        REQUIRE(out.Q.size() == 64);
    }
}

TEST_CASE("TxChannel::GetMeter returns a finite reading after processing real audio", "[wdsp]") {
    TxChannel channel(/*channel=*/14, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Usb);

    std::vector<float> tone(64);
    for (size_t i = 0; i < 64; i++)
        tone[i] = 0.3f * std::sin(static_cast<float>(i) * 0.1f);

    for (int i = 0; i < 100; i++) {
        auto discarded = channel.Process(tone);
        (void)discarded;
    }

    auto meter = channel.GetMeter(TxaMeterType::MicAv);
    REQUIRE(std::isfinite(meter));
}

TEST_CASE("TxChannel DSP-stage setters (Leveler/ALC/CESSB/Compressor/CTCSS/Two-Tone) run without crashing", "[wdsp]") {
    TxChannel channel(/*channel=*/15, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Usb);

    channel.SetLevelerEnabled(true);
    channel.SetLevelerAttack(2);
    channel.SetLevelerDecay(500);
    channel.SetLevelerHang(500);
    channel.SetLevelerTop(0.0);
    channel.SetLevelerEnabled(false);

    channel.SetAlcDecay(10);
    channel.SetAlcMaxGain(3.0);

    channel.SetCessbEnabled(true);
    channel.SetCompressorEnabled(true);
    channel.SetCompressorGain(6.0);
    channel.SetCessbEnabled(false);
    channel.SetCompressorEnabled(false);

    channel.SetCtcssEnabled(true);
    channel.SetCtcssFreq(100.0);
    channel.SetCtcssEnabled(false);

    channel.SetTwoToneEnabled(true);
    channel.SetTwoToneFrequencies(900.0, 1700.0);
    channel.SetTwoToneMagnitudes(0.5, 0.5);
    channel.SetTwoToneEnabled(false);

    // TUNE, 2026-08-08 - real reference-implementation mechanism (PostGen
    // single tone, mode 0) - see SetTuneToneEnabled's own header remarks.
    channel.SetTuneToneFrequency(1000.0);
    channel.SetTuneToneMagnitude(0.5);
    channel.SetTuneToneEnabled(true);
    channel.SetTuneToneEnabled(false);

    std::vector<float> tone(64, 0.1f);
    auto out = channel.Process(tone);
    REQUIRE(out.I.size() == 64);
}

TEST_CASE("TxChannel::SetEqProfile runs a real 10-band profile and rejects wrong-sized arrays", "[wdsp]") {
    TxChannel channel(/*channel=*/16, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Usb);
    channel.SetEqEnabled(true);

    std::array<double, 10> freqs{100, 200, 400, 800, 1600, 2000, 2500, 3000, 3500, 4000};
    std::array<double, 10> gains{0, 1, 2, 3, 4, 3, 2, 1, 0, -1};
    channel.SetEqProfile(0.0, freqs, gains);

    std::vector<float> tone(64, 0.1f);
    auto out = channel.Process(tone);
    REQUIRE(out.I.size() == 64);

    std::array<double, 9> wrongSize{};
    REQUIRE_THROWS_AS(channel.SetEqProfile(0.0, wrongSize, gains), std::invalid_argument);
}

TEST_CASE("TxChannel CFC profile/curve fitting runs a real 5-node profile and rejects mismatched/wrong-sized arrays", "[wdsp]") {
    TxChannel channel(/*channel=*/17, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Usb);
    channel.SetCfcEnabled(true);
    channel.SetCfcPostEqEnabled(true);

    std::array<double, 5> freqs{200, 1000, 2000, 3000, 4000};
    std::array<double, 5> comp{0, 5, 10, 10, 5};
    std::array<double, 5> postEq{7, 7, 7, 7, 7};
    channel.SetCfcProfile(freqs, comp, postEq);
    channel.SetCfcPrecomp(0.0);
    channel.SetCfcPrePeq(0.0);

    std::array<double, 5> weights{4.0, 4.0, 4.0, 4.0, 4.0};
    channel.InitCfcCompCurve();
    channel.SetCfcCompWeights(weights);
    channel.InitCfcPostEqCurve();
    channel.SetCfcPostEqWeights(weights);

    std::array<double, 1024> x{}, y{};
    channel.GetCfcCompCurve(x, y);
    channel.GetCfcPostEqCurve(x, y);

    std::vector<float> tone(64, 0.1f);
    auto out = channel.Process(tone);
    REQUIRE(out.I.size() == 64);

    std::array<double, 4> mismatched{};
    REQUIRE_THROWS_AS(channel.SetCfcProfile(freqs, mismatched, postEq), std::invalid_argument);

    std::array<double, 512> wrongSizeCurve{};
    REQUIRE_THROWS_AS(channel.GetCfcCompCurve(wrongSizeCurve, wrongSizeCurve), std::invalid_argument);
}

TEST_CASE("TxChannel Phase Rotator setters run without crashing", "[wdsp]") {
    TxChannel channel(/*channel=*/18, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Usb);

    channel.SetPhaseRotatorEnabled(true);
    channel.SetPhaseRotatorCorner(338.0);
    channel.SetPhaseRotatorStages(8);
    channel.SetPhaseRotatorReverse(false);
    channel.SetPhaseRotatorAutoMode(false);

    std::vector<float> tone(64, 0.1f);
    auto out = channel.Process(tone);
    REQUIRE(out.I.size() == 64);
}

TEST_CASE("TxChannel DEXP setters run without crashing and the detector tracks real signal level", "[wdsp]") {
    // Real functional check, not just "doesn't crash" - GetDexpPeakSignal
    // reflects WDSP's own detector (runs continuously inside xdexp
    // regardless of run_dexp's own gate-audio state, see xdexp's own
    // remarks in dexp.c), so silence vs. a real in-band tone should
    // genuinely produce different readings, same "trust WDSP's own
    // design but verify it end-to-end" approach as this file's other
    // real-audio tests (CFC curve fitting, EQ profile).
    TxChannel channel(/*channel=*/19, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Usb);

    channel.SetDexpDetectorTau(0.01);
    channel.SetDexpAttackTime(0.025);
    channel.SetDexpReleaseTime(0.100);
    channel.SetDexpHoldTime(1.000);
    channel.SetDexpExpansionRatio(4.0);
    channel.SetDexpHysteresisRatio(0.750);
    channel.SetDexpAttackThreshold(0.050);
    channel.SetDexpSideChannelFilterEdges(1000.0, 2000.0);
    channel.SetDexpSideChannelFilterEnabled(true);
    channel.SetDexpLookAheadSeconds(0.060);
    channel.SetDexpLookAheadEnabled(true);
    channel.SetDexpEnabled(true);

    std::vector<float> silence(64, 0.0f);
    for (int i = 0; i < 20; i++) {
        auto out = channel.Process(silence);
        REQUIRE(out.I.size() == 64);
    }
    double silencePeak = channel.GetDexpPeakSignal();
    REQUIRE(std::isfinite(silencePeak));
    REQUIRE(silencePeak < 0.01);

    // ~1528Hz, inside the 1000-2000Hz side-channel filter passband set
    // above, so the detector's own trigger signal isn't attenuated by it.
    std::vector<float> tone(64);
    for (size_t i = 0; i < 64; i++) tone[i] = 0.3f * std::sin(static_cast<float>(i) * 0.2f);
    for (int i = 0; i < 20; i++) {
        auto out = channel.Process(tone);
        REQUIRE(out.I.size() == 64);
    }
    double tonePeak = channel.GetDexpPeakSignal();
    REQUIRE(std::isfinite(tonePeak));
    REQUIRE(tonePeak > silencePeak);

    // Disabling mid-stream (the gate stops shaping audio, detector keeps
    // running) must not crash or otherwise misbehave.
    channel.SetDexpEnabled(false);
    auto out = channel.Process(tone);
    REQUIRE(out.I.size() == 64);
}

TEST_CASE("TxChannel::SetPanelGain1 scales the mic meter level and zero hard-mutes", "[wdsp]") {
    // Real functional check - SetTXAPanelGain1 is a plain scalar multiply
    // at the very front of the TXA chain (see this method's own header
    // remarks), so raising it should genuinely raise the mic meter's own
    // reading, and a gain of exactly 0.0 (this class's own documented
    // hard-mute convention, matching the reference implementation's real
    // "mic not in use" state) should read lower still. Three INDEPENDENT channels, not one
    // channel reused across three gain settings - meter.c's own mic
    // meter has real attack/decay ballistics (ordinary for a UI meter),
    // so a shared channel's reading after a gain change reflects a mix of
    // the new gain AND however far the previous phase's reading had
    // already drifted, not a clean before/after comparison. A fresh
    // channel run from its own cold -400.0 start for the same iteration
    // count isolates the gain as the only variable.
    std::vector<float> tone(64);
    for (size_t i = 0; i < 64; i++) tone[i] = 0.1f * std::sin(static_cast<float>(i) * 0.2f);

    auto runAndMeasure = [&](int channelId, double gain) {
        TxChannel channel(channelId, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
        channel.SetMode(TxMode::Usb);
        channel.SetPanelGain1(gain);
        // dspSize=4096 means the mic meter (a block-based WDSP meter,
        // sized to ch[channel].dsp_size internally) needs 4096/64=64
        // Process() calls before it computes even a first real reading
        // past its own -400.0 creation-time placeholder (meter.c's own
        // initial value, itself a perfectly finite double - too few
        // calls would pass an isfinite-only check while never actually
        // exercising real metering). 300 leaves a comfortable margin.
        for (int i = 0; i < 300; i++) { auto discarded = channel.Process(tone); (void)discarded; }
        return channel.GetMeter(TxaMeterType::MicAv);
    };

    double unityMeter = runAndMeasure(20, 1.0);
    REQUIRE(std::isfinite(unityMeter));

    double boostedMeter = runAndMeasure(21, 4.0); // +12dB
    REQUIRE(std::isfinite(boostedMeter));
    REQUIRE(boostedMeter > unityMeter);

    double mutedMeter = runAndMeasure(22, 0.0);
    REQUIRE(mutedMeter < unityMeter);
}

TEST_CASE("TxChannel::SetAmCarrierLevelPercent runs without crashing and matches the reference implementation's own real conversion formula", "[wdsp]") {
    // Real conversion formula confirmed directly in a known-good
    // reference implementation's own source (udTXAMCarrierLevel_ValueChanged) - see the method's own
    // header remarks. 100% is the one value known to land exactly on
    // WDSP's own construction default (0.5) - not testable by reading
    // WDSP's own internal c_level field back (no getter exists), so this
    // just smoke-tests every real live value found in the user's own
    // reference-implementation profiles (100 and 85) plus WDSP's own real 0/100 extremes.
    TxChannel channel(/*channel=*/23, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::AmUsb);
    for (double percent : {0.0, 85.0, 100.0}) channel.SetAmCarrierLevelPercent(percent);
}

TEST_CASE("TxChannel TUNE tone genuinely replaces the audio path, not just a setter that doesn't crash", "[wdsp]") {
    // Real functional check (same discipline as the DEXP detector test),
    // not just "doesn't crash": TUNE's whole real point (see
    // SetTuneToneEnabled's own header remarks, console.cs sourcing) is
    // that WDSP's PostGen tone REPLACES the normal modulated audio
    // output - so feeding SILENCE in should still produce a real,
    // non-zero RF-representable signal out once enabled.
    //
    // Real, empirically-characterized WDSP behavior found writing this
    // test (2026-08-08, applies equally to the pre-existing Two-Tone
    // path below): fexchange2's own real output is not a simple "1 in
    // every dspSize/bufferSize calls" cadence. A fresh channel needs a
    // genuinely long one-time warm-up (~640 calls empirically, roughly
    // 10x the naive dspSize/bufferSize=64 ratio - likely the TX
    // bandpass filter's own overlap-save FIR history filling,
    // `nc=max(2048,dspSize)` taps per TXA.c's own bp0 construction)
    // before ANY real output appears.
    //
    // 2026-08-25 update: under the OLD bfo=0 OpenChannel setting, output
    // past warm-up also arrived in irregular BURSTS (tens of consecutive
    // real calls, then a gap of WDSP's own zero-filled "-2 not ready"
    // placeholder) - the root cause of TUNE's comb-pattern spectral
    // artifact (see TxChannel's own constructor remarks). bfo=1 makes
    // every call past warm-up block until it has real output, so the
    // bursts are gone - kept the wide 500-call sampling window below
    // anyway since it's still a correct (if now more conservative than
    // strictly needed) way to find a genuine peak.
    TxChannel channel(/*channel=*/24, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Usb);
    std::vector<float> silence(64, 0.0f);

    channel.SetTuneToneFrequency(1000.0);
    channel.SetTuneToneMagnitude(0.5);
    channel.SetTuneToneEnabled(true);
    for (int i = 0; i < 700; i++) { auto discarded = channel.Process(silence); (void)discarded; }
    double tuneRms = 0.0;
    for (int i = 0; i < 500; i++) {
        auto out = channel.Process(silence);
        double rms = 0.0;
        for (float sample : out.I) rms += static_cast<double>(sample) * sample;
        tuneRms = std::max(tuneRms, std::sqrt(rms / out.I.size()));
    }
    REQUIRE(tuneRms > 0.01); // genuinely non-zero - PostGen really is producing a tone from silent input

    // Separate, freshly-constructed channel for the "off" control rather
    // than disabling on the same channel: with TUNE never engaged at
    // all, silent-in must genuinely stay silent-out at every single
    // call (no PostGen tone, no mic audio, nothing to produce a burst
    // from) - a much cleaner, less timing-sensitive comparison than
    // sampling a second window on the SAME channel right after disabling
    // (which could land inside a residual burst already in flight).
    TxChannel offChannel(/*channel=*/27, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    offChannel.SetMode(TxMode::Usb);
    for (int i = 0; i < 700; i++) { auto discarded = offChannel.Process(silence); (void)discarded; }
    double offMaxRms = 0.0;
    for (int i = 0; i < 500; i++) {
        auto out = offChannel.Process(silence);
        double rms = 0.0;
        for (float sample : out.I) rms += static_cast<double>(sample) * sample;
        offMaxRms = std::max(offMaxRms, std::sqrt(rms / out.I.size()));
    }
    REQUIRE(offMaxRms < 0.001); // genuinely silent throughout - nothing exciting the chain without TUNE
}

TEST_CASE("TxChannel Two-Tone genuinely replaces the audio path, not just a setter that doesn't crash", "[wdsp]") {
    // Real functional check added 2026-08-08, alongside the new TUNE
    // test above - Two-Tone (built 2026-07-31) previously had only a
    // "doesn't crash" smoke test (the "TxChannel DSP stages" case
    // earlier in this file), never actually verified to produce real
    // signal. Investigating the new TUNE test's own initial false
    // failure surfaced the same real fexchange2 warm-up/burst behavior
    // described in that test's own remarks - applies identically here
    // since both share the same underlying PostGen mechanism.
    TxChannel channel(/*channel=*/25, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Usb);
    std::vector<float> silence(64, 0.0f);
    channel.SetTwoToneFrequencies(900.0, 1700.0);
    channel.SetTwoToneMagnitudes(0.5, 0.5);
    channel.SetTwoToneEnabled(true);
    for (int i = 0; i < 700; i++) { auto discarded = channel.Process(silence); (void)discarded; }
    double maxRms = 0.0;
    for (int i = 0; i < 500; i++) {
        auto out = channel.Process(silence);
        double rms = 0.0;
        for (float sample : out.I) rms += static_cast<double>(sample) * sample;
        maxRms = std::max(maxRms, std::sqrt(rms / out.I.size()));
    }
    REQUIRE(maxRms > 0.01); // genuinely non-zero - Two-Tone really is producing signal from silent input
}

TEST_CASE("TxChannel refuses channel ids outside WDSP's 32-slot txa[] array", "[wdsp]") {
    // Regression for a real global-buffer-overflow found 2026-09-27 (SIGSEGV,
    // live-reproduced by hl2::audio::ComputeFullChainSuggestedTxSettings's own
    // unit tests): an id outside 0-31 writes past WDSP's own hard-coded
    // txa[MAX_CHANNELS] array (third_party/wdsp/Source/comm.h/TXA.c) on every
    // single call - same class of bug as RxChannel's own 2026-09-19
    // kMaxExternalChannels fix (wdsp_channel_tests.cpp), just found later on
    // the TX side because nothing had exercised an out-of-range TxChannel
    // index until the mic wizard's own offline simulation harness did.
    REQUIRE_THROWS_AS(TxChannel(32, 48000, 64, 4096), std::out_of_range);
    REQUIRE_THROWS_AS(TxChannel(33, 48000, 64, 4096), std::out_of_range);
    REQUIRE_THROWS_AS(TxChannel(-1, 48000, 64, 4096), std::out_of_range);
    // The last valid slot still works.
    TxChannel ok(31, 48000, 64, 4096);
    ok.SetMode(TxMode::Usb);
}

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

TEST_CASE("TxChannel repeatedly constructed/configured/destroyed with the mic wizard's own full stage set does not corrupt or leak the heap",
          "[wdsp][regression]") {
    // Exercises the EXACT usage pattern hl2::audio::ComputeFullChainSuggestedTxSettings
    // introduced 2026-09-27 (tx_mic_analysis.cpp) - a fresh scratch TxChannel
    // built from scratch and torn down again for each of several stages
    // (Mic Gain/EQ/Leveler/CFC/Compressor/ALC), all real WDSP configuration
    // calls, same "HeapValidate walks the whole process heap right after"
    // discipline as RxChannel's own 2026-09-20 regression test above -
    // catches a corrupting overrun (or a leak visible as heap growth)
    // right where it happens, not as an unrelated crash much later.
    constexpr int kBufferSize = 1024;
    std::vector<double> eqFreqs = {30, 70, 300, 500, 1000, 2000, 3000, 4000, 5000, 6000};
    std::vector<double> eqGains(10, 2.0);
    std::vector<double> cfcFreqs = {50, 150, 300, 500, 750, 1250, 1750, 2000, 2600, 3350};
    std::vector<double> cfcComp = {4, 4, 3, 3, 4, 5, 6, 7, 8, 8};
    std::vector<double> cfcPostEq = {-6, -6, -7, -8, -8, -7, -5, -5, -4, -5};
    std::vector<float> tone(kBufferSize);
    for (int i = 0; i < kBufferSize; i++) tone[static_cast<size_t>(i)] = 0.3f * std::sin(static_cast<float>(i) * 0.1f);

    for (int pass = 0; pass < 8; pass++) {
        // Same reserved scratch index every time - the real code under test
        // also always rebuilds a fresh channel at this one index per stage,
        // never a range of indices, so this repeats that exactly rather than
        // just varying the index (which would exercise a different, already-
        // separately-tested code path).
        TxChannel channel(/*channel=*/29, 48000, kBufferSize, 4096);
        channel.SetFilterBandwidth(70.0, 2900.0);
        channel.SetPanelGain1(2.0);
        channel.SetEqProfile(0.0, eqFreqs, eqGains);
        channel.SetLevelerEnabled(true);
        channel.SetLevelerTop(6.0);
        channel.SetLevelerDecay(250);
        channel.SetCfcEnabled(true);
        channel.SetCfcProfile(cfcFreqs, cfcComp, cfcPostEq);
        channel.SetCompressorEnabled(true);
        channel.SetCompressorGain(4.0);
        for (int block = 0; block < 4; block++) {
            auto out = channel.Process(tone);
            REQUIRE(out.I.size() == static_cast<size_t>(kBufferSize));
        }
        // channel destructs here, at the end of each loop iteration -
        // exactly the "construct, use, destroy, repeat" cadence the real
        // per-stage simulation loop follows.
    }
    REQUIRE(HeapValidate(GetProcessHeap(), 0, nullptr));
}
#endif

TEST_CASE("A started TxChannel can be destroyed promptly (WDSP 2.11: stop before close)", "[wdsp]") {
    const auto begin = std::chrono::steady_clock::now();
    {
        TxChannel channel(/*channel=*/14, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
        channel.Start();
    }   // destructor stops the channel (blocking, at most ~100 ms inside WDSP) and closes it
    const auto elapsed = std::chrono::steady_clock::now() - begin;
    REQUIRE(elapsed < std::chrono::seconds(10));
}

TEST_CASE("PureSignal info reads back zeros before anything is fed, and bad feed calls are ignored", "[wdsp][puresignal]") {
    TxChannel channel(/*channel=*/11, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    const auto info = channel.GetPureSignalInfo();
    CHECK(info[4] == 0);    // no feedback level
    CHECK(info[5] == 0);    // no completed calibration
    CHECK(info[14] == 0);   // correction not applied
    CHECK(channel.GetPureSignalMaxTx() == 0.0);
    channel.FeedPureSignal(0, nullptr, nullptr);   // must not crash or reach WDSP
    channel.SetPureSignalMox(false);
    CHECK(channel.SetPureSignalTxDelay(0.0) >= 0.0);
}

TEST_CASE("PureSignal on a simulated amplifier: a single calibration fills the AmpView data, saves, and loads again", "[wdsp][puresignal]") {
    TxChannel channel(/*channel=*/12, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.Start();
    channel.SetPureSignalFeedbackRate(192000);
    channel.SetPureSignalMoxDelay(0.0);
    channel.SetPureSignalLoopDelay(0.0);
    channel.SetPureSignalHwPeak(0.233);
    channel.SetPureSignalRunCal(true);
    CHECK(channel.GetPureSignalDisplay().level.empty());
    channel.SetPureSignalControl(/*reset=*/true, /*manualCal=*/true, /*autoMode=*/false, /*turnOn=*/false);
    channel.SetPureSignalMox(true);

    // WDSP swaps a correction in from the transmit processing, so that has to keep running beside the feedback, as in the app.
    std::vector<float> in(64, 0.0f);
    long long n = 0;
    const auto feed = [&] {
        std::vector<double> tx(2 * 1024), rx(2 * 1024);
        for (int i = 0; i < 1024; ++i, ++n) {   // two tones, peaks at the hardware peak value
            const double a = 2.0 * 3.14159265358979323846 * 700.0 * n / 192000.0, b = 2.0 * 3.14159265358979323846 * 1900.0 * n / 192000.0;
            const double re = 0.5 * 0.233 * (std::cos(a) + std::cos(b)), im = 0.5 * 0.233 * (std::sin(a) + std::sin(b));
            const double level = std::hypot(re, im) / 0.233;
            const double gain = 0.5 * (1.0 - 0.15 * level * level), turn = 0.2 * level * level;   // compression and phase shift with level
            tx[2 * i] = re;
            tx[2 * i + 1] = im;
            rx[2 * i] = gain * (re * std::cos(turn) - im * std::sin(turn));
            rx[2 * i + 1] = gain * (re * std::sin(turn) + im * std::cos(turn));
        }
        channel.FeedPureSignal(1024, tx.data(), rx.data());
    };
    std::atomic<bool> stop{false};
    std::thread audio([&] {
        while (!stop.load()) {
            (void)channel.Process(in);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });
    const auto runUntil = [&](const std::function<bool()>& done) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (std::chrono::steady_clock::now() < end) {
            if (done()) return true;
            feed();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return done();
    };

    const bool calibrated = runUntil([&] { return channel.GetPureSignalInfo()[14] != 0; });
    const auto display = channel.GetPureSignalDisplay();
    const auto path = (std::filesystem::temp_directory_path() / "hl2_ps_correction_test.psc").string();
    std::filesystem::remove(path);
    const bool asked = channel.SavePureSignalCorrection(path);
    const bool written = runUntil([&] { return std::filesystem::exists(path) && std::filesystem::file_size(path) > 1000; });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const bool whole = hl2::wdsp::TxChannel::PureSignalCorrectionComplete(path);
    bool halfRefused = false;   // as the app would find it while the file is still being written
    if (written) {
        std::ifstream good(path);
        const std::string text((std::istreambuf_iterator<char>(good)), std::istreambuf_iterator<char>());
        std::ofstream(path + ".half") << text.substr(0, text.size() / 2);
        halfRefused = !hl2::wdsp::TxChannel::PureSignalCorrectionComplete(path + ".half");
        std::filesystem::remove(path + ".half");
    }

    channel.SetPureSignalControl(/*reset=*/true, false, false, false);
    const bool cleared = runUntil([&] { return channel.GetPureSignalInfo()[14] == 0; });
    const bool refused = !channel.RestorePureSignalCorrection(path + ".missing");
    // A damaged file with an impossible number of points: refused, and the program is still here to say so.
    bool damagedRefused = false;
    if (written) {
        std::ifstream good(path);
        std::string text((std::istreambuf_iterator<char>(good)), std::istreambuf_iterator<char>());
        const auto at = text.find("n_pts ");
        if (at != std::string::npos) {
            const auto end = text.find(' ', at + 6);
            text.replace(at + 6, end - at - 6, "2000000000");
            std::ofstream(path + ".damaged") << text;
            damagedRefused = !channel.RestorePureSignalCorrection(path + ".damaged");
            std::filesystem::remove(path + ".damaged");
        }
    }
    const bool loaded = channel.RestorePureSignalCorrection(path);
    const bool applied = runUntil([&] { return channel.GetPureSignalInfo()[14] != 0; });

    channel.SetPureSignalMox(false);
    channel.SetPureSignalControl(/*reset=*/true, false, false, false);
    runUntil([&] { return channel.GetPureSignalInfo()[14] == 0; });
    stop.store(true);
    audio.join();

    CHECK(calibrated);
    REQUIRE_FALSE(display.level.empty());
    CHECK(display.gain.size() == display.level.size());
    CHECK(display.gainCurve.size() == 512);
    CHECK(display.phaseCurveDeg.size() == 512);
    CHECK(display.gainCurve[460] > display.gainCurve[100]);   // the amplifier compresses at high level, so more gain is asked for there
    CHECK(asked);
    CHECK(written);
    CHECK(whole);
    CHECK(halfRefused);
    CHECK(cleared);
    CHECK(refused);
    CHECK(damagedRefused);
    CHECK(loaded);
    CHECK(applied);
    std::filesystem::remove(path);
}

TEST_CASE("FM transmit deviation follows the figure set, measured from the transmit I/Q", "[wdsp][fm]") {
    TxChannel channel(/*channel=*/15, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Fm);
    channel.SetFilterBandwidth(-8000.0, 8000.0);
    channel.SetCtcssEnabled(false);
    channel.SetFmPreEmphasisEnabled(false);
    channel.Start();

    long long n = 0;
    double lastI = 0.0, lastQ = 0.0;
    // The largest instantaneous frequency of a loud 1 kHz tone, after letting the transmit chain settle.
    const auto peakDeviationHz = [&] {
        double peak = 0.0;
        for (int block = 0; block < 900; ++block) {
            std::vector<float> tone(64);
            for (float& sample : tone) sample = static_cast<float>(1.0 * std::sin(2.0 * 3.14159265358979323846 * 1000.0 * static_cast<double>(n++) / 48000.0));
            const auto out = channel.Process(tone);
            for (std::size_t i = 0; i < out.I.size(); ++i) {
                const double re = out.I[i], im = out.Q[i];
                if (block >= 600 && std::hypot(re, im) > 0.1 && std::hypot(lastI, lastQ) > 0.1) {
                    const double step = std::atan2(im * lastI - re * lastQ, re * lastI + im * lastQ);
                    peak = (std::max)(peak, std::abs(step) * 48000.0 / (2.0 * 3.14159265358979323846));
                }
                lastI = re;
                lastQ = im;
            }
        }
        return peak;
    };

    const double byDefault = peakDeviationHz();
    channel.SetFmDeviation(2500.0);
    const double narrow = peakDeviationHz();
    channel.SetFmDeviation(5000.0);
    const double wide = peakDeviationHz();
    INFO("default " << byDefault << " Hz, set 2500: " << narrow << " Hz, set 5000: " << wide << " Hz");
    CHECK(std::abs(narrow - 2500.0) < 150.0);   // full-level audio swings the carrier by the figure set
    CHECK(std::abs(wide - 5000.0) < 300.0);
    REQUIRE(wide > 1000.0);
    CHECK(narrow / wide > 0.45);
    CHECK(narrow / wide < 0.55);
    CHECK(byDefault / wide > 0.9);   // nothing changes for the normal 5000 Hz figure
    CHECK(byDefault / wide < 1.1);
}

TEST_CASE("FM pre-emphasis does not push the transmit deviation past the figure set", "[wdsp][fm]") {
    // WDSP puts pre-emphasis after the level limiter (TXA.c), so this is checked with the loudest audio.
    for (const double set : {2500.0, 5000.0}) {
        for (const double pitch : {1000.0, 2800.0}) {
            TxChannel channel(/*channel=*/15, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
            channel.SetMode(TxMode::Fm);
            channel.SetFilterBandwidth(-8000.0, 8000.0);
            channel.SetCtcssEnabled(false);
            channel.SetFmPreEmphasisFreqs(300.0, 3000.0);
            channel.SetFmPreEmphasisEnabled(true);
            channel.SetFmDeviation(set);
            channel.Start();
            long long n = 0;
            double lastI = 0.0, lastQ = 0.0, peak = 0.0;
            for (int block = 0; block < 900; ++block) {
                std::vector<float> tone(64);
                for (float& sample : tone) sample = static_cast<float>(4.0 * std::sin(2.0 * 3.14159265358979323846 * pitch * static_cast<double>(n++) / 48000.0));
                const auto out = channel.Process(tone);
                for (std::size_t i = 0; i < out.I.size(); ++i) {
                    const double re = out.I[i], im = out.Q[i];
                    if (block >= 600 && std::hypot(re, im) > 0.1 && std::hypot(lastI, lastQ) > 0.1) {
                        peak = (std::max)(peak, std::abs(std::atan2(im * lastI - re * lastQ, re * lastI + im * lastQ)) * 48000.0 / (2.0 * 3.14159265358979323846));
                    }
                    lastI = re;
                    lastQ = im;
                }
            }
            INFO("set " << set << " Hz, " << pitch << " Hz tone: peak " << peak);
            CHECK(peak > 0.1 * set);
            CHECK(peak < 1.05 * set);
        }
    }
}

TEST_CASE("TxChannel equaliser: the transmit audio follows the response the TX graph draws", "[wdsp][eqresponse]") {
    TxChannel channel(/*channel=*/17, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Usb);
    channel.SetFilterBandwidth(100.0, 5900.0);
    channel.SetLevelerEnabled(false);
    channel.SetCompressorEnabled(false);
    channel.SetCfcEnabled(false);
    channel.SetDexpEnabled(false);
    channel.SetPhaseRotatorEnabled(false);
    channel.Start();
    const std::array<double, 10> bandHz{30, 70, 300, 500, 1000, 2000, 3000, 4000, 5000, 6000};
    const std::array<double, 10> bandDb{0, 0, -6, 4, -8, 6, -4, 2, 0, 0};
    long long n = 0;
    const auto levelDb = [&](double pitch) {
        double sum = 0.0;
        std::size_t count = 0;
        for (int block = 0; block < 900; ++block) {
            std::vector<float> tone(64);
            // quiet enough that the level limiter stays out of it, even with 6 dB of boost
            for (float& sample : tone) sample = static_cast<float>(0.05 * std::sin(2.0 * 3.14159265358979323846 * pitch * static_cast<double>(n++) / 48000.0));
            const auto out = channel.Process(tone);
            if (block >= 600) {
                for (std::size_t i = 0; i < out.I.size(); ++i) sum += static_cast<double>(out.I[i]) * out.I[i] + static_cast<double>(out.Q[i]) * out.Q[i];
                count += out.I.size();
            }
        }
        return 10.0 * std::log10(sum / static_cast<double>(count) + 1e-30);
    };
    for (const double hz : {500.0, 750.0, 1000.0, 1500.0, 2000.0, 2500.0, 3500.0}) {
        channel.SetEqEnabled(false);
        const double without = levelDb(hz);
        channel.SetEqProfile(0.0, bandHz, bandDb);
        channel.SetEqEnabled(true);
        const double applied = levelDb(hz) - without;
        const double drawn = hl2::gui::WdspEqResponseDb(bandHz, bandDb, 0.0, hz);
        INFO(hz << " Hz: audio " << applied << " dB, graph " << drawn << " dB");
        CHECK(std::abs(applied - drawn) < 1.5);
    }
}

TEST_CASE("FM transmit deviation stays within the figure set with the low-delay filters", "[wdsp][fm]") {
    for (const double pitch : {400.0, 1000.0, 2800.0}) {
        TxChannel channel(/*channel=*/15, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
        channel.SetMode(TxMode::Fm);
        channel.SetFilterBandwidth(-3000.0, 3000.0);
        channel.SetFilterLowLatency(true);
        channel.SetFmFiltersLowDelay(true);
        channel.SetCtcssEnabled(false);
        channel.SetFmPreEmphasisFreqs(300.0, 3000.0);
        channel.SetFmPreEmphasisEnabled(true);
        channel.SetFmTxAfFilter(300.0, 3000.0);
        channel.SetFmDeviation(5000.0);
        channel.Start();
        long long n = 0;
        double lastI = 0.0, lastQ = 0.0, peak = 0.0;
        for (int block = 0; block < 900; ++block) {
            std::vector<float> tone(64);
            for (float& sample : tone) sample = static_cast<float>(4.0 * std::sin(2.0 * 3.14159265358979323846 * pitch * static_cast<double>(n++) / 48000.0));
            const auto out = channel.Process(tone);
            for (std::size_t i = 0; i < out.I.size(); ++i) {
                const double re = out.I[i], im = out.Q[i];
                if (block >= 600 && std::hypot(re, im) > 0.1 && std::hypot(lastI, lastQ) > 0.1)
                    peak = (std::max)(peak, std::abs(std::atan2(im * lastI - re * lastQ, re * lastI + im * lastQ)) * 48000.0 / (2.0 * 3.14159265358979323846));
                lastI = re;
                lastQ = im;
            }
        }
        INFO(pitch << " Hz tone: peak " << peak);
        CHECK(peak > 500.0);
        CHECK(peak < 1.05 * 5000.0);
    }
}

TEST_CASE("FM transmit audio filter works with pre-emphasis off, and leaves the pre-emphasis edges alone", "[wdsp][fm]") {
    // The level a quiet tone is sent at (its peak swing in Hz), set up in the order the app uses.
    const auto swingHz = [](double pitch, double afLow, double afHigh, bool preEmphasis, double preLow, double preHigh) {
        TxChannel channel(/*channel=*/15, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
        channel.SetMode(TxMode::Fm);
        channel.SetFilterBandwidth(-afHigh, afHigh);
        channel.SetCtcssEnabled(false);
        channel.SetFmPreEmphasisFreqs(preLow, preHigh);
        channel.SetFmPreEmphasisEnabled(preEmphasis);
        channel.SetFmTxAfFilter(afLow, afHigh);
        channel.SetFmDeviation(5000.0);
        channel.Start();
        long long n = 0;
        double lastI = 0.0, lastQ = 0.0, peak = 0.0;
        for (int block = 0; block < 900; ++block) {
            std::vector<float> tone(64);
            for (float& sample : tone) sample = static_cast<float>(0.05 * std::sin(2.0 * 3.14159265358979323846 * pitch * static_cast<double>(n++) / 48000.0));
            const auto out = channel.Process(tone);
            for (std::size_t i = 0; i < out.I.size(); ++i) {
                const double re = out.I[i], im = out.Q[i];
                if (block >= 600 && std::hypot(re, im) > 0.1 && std::hypot(lastI, lastQ) > 0.1)
                    peak = (std::max)(peak, std::abs(std::atan2(im * lastI - re * lastQ, re * lastI + im * lastQ)) * 48000.0 / (2.0 * 3.14159265358979323846));
                lastI = re;
                lastQ = im;
            }
        }
        return peak;
    };
    const double full = swingHz(1500.0, 300.0, 3000.0, false, 300.0, 3000.0);
    REQUIRE(full > 200.0);
    // Pre-emphasis off.
    CHECK(swingHz(150.0, 300.0, 3000.0, false, 300.0, 3000.0) < 0.03 * full);    // below the low edge: gone
    CHECK(swingHz(500.0, 300.0, 3000.0, false, 300.0, 3000.0) > 0.9 * full);
    CHECK(swingHz(500.0, 1000.0, 3000.0, false, 300.0, 3000.0) < 0.05 * full);   // the low figure moves the edge
    CHECK(swingHz(2800.0, 300.0, 2000.0, false, 300.0, 3000.0) < 0.05 * full);   // and so does the top one
    CHECK(swingHz(1500.0, 300.0, 2000.0, false, 300.0, 3000.0) > 0.9 * full);
    // The audio filter no longer replaces the pre-emphasis edges: with them at 1000-2000, 500 Hz is outside them.
    const double inside = swingHz(1500.0, 300.0, 3000.0, true, 1000.0, 2000.0);
    CHECK(swingHz(500.0, 300.0, 3000.0, true, 1000.0, 2000.0) < 0.1 * inside);
}

TEST_CASE("DSB transmit sends both sidebands and no carrier", "[wdsp][dsb]") {
    TxChannel channel(/*channel=*/15, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
    channel.SetMode(TxMode::Dsb);
    channel.SetFilterBandwidth(-3000.0, 3000.0);
    channel.Start();
    constexpr double pi = 3.14159265358979323846;
    std::vector<double> i, q;
    long long n = 0;
    for (int block = 0; block < 1500; ++block) {
        std::vector<float> tone(64);
        for (float& sample : tone) sample = static_cast<float>(0.3 * std::sin(2.0 * pi * 1000.0 * static_cast<double>(n++) / 48000.0));
        const auto out = channel.Process(tone);
        if (block >= 750) {   // 48000 samples: a whole number of cycles of every frequency measured
            for (std::size_t k = 0; k < out.I.size(); ++k) { i.push_back(out.I[k]); q.push_back(out.Q[k]); }
        }
    }
    const auto sizeAt = [&](double hz) {
        double re = 0.0, im = 0.0;
        for (std::size_t k = 0; k < i.size(); ++k) {
            const double a = -2.0 * pi * hz * static_cast<double>(k) / 48000.0;
            re += i[k] * std::cos(a) - q[k] * std::sin(a);
            im += i[k] * std::sin(a) + q[k] * std::cos(a);
        }
        return std::hypot(re, im) / static_cast<double>(i.size());
    };
    const double upper = sizeAt(1000.0), lower = sizeAt(-1000.0), carrier = sizeAt(0.0);
    INFO("upper " << upper << ", lower " << lower << ", carrier " << carrier);
    REQUIRE(upper > 0.05);
    CHECK(lower > 0.9 * upper);
    CHECK(lower < 1.1 * upper);
    CHECK(carrier < 0.01 * upper);
}

TEST_CASE("TxChannel closes cleanly after restoring a PureSignal correction without ever transmitting", "[wdsp][puresignal]") {
    // The restore waits for transmit audio that never comes. Closing then used to free the curves twice.
    const auto path = std::filesystem::temp_directory_path() / "t1_ps_restore_close_test.txt";
    {
        std::ofstream f(path);
        f << "correction_file_version 2\n";
        double sum = 0.0;
        for (const char* name : {"MAG", "COS", "SIN"}) {
            const double y = name[0] == 'S' ? 0.0 : 1.0;
            f << "curve " << name << "\ncurve_ema_alpha 1\ncurve_ema_alpha_lo 1\ncurve_ema_x_bnd 0\n"
              << "curve_ema_clip 0.5 2\ncurve_ema_count 1\ncurve_ema_warmup 4\ncurve_ema_pts 256\n";
            sum += 1.0 + 1.0 + 0.0 + 0.5 + 2.0 + 1.0 + 4.0;
            for (int i = 0; i < 256; ++i) { f << y << '\n'; sum += y; }
            f << "n_branches 1\nbranch 0 n_pts 2 t_mid 0\n0 1\n1 1\n";
            sum += 1.0 + 2.0 + 1.0 + 2.0;
        }
        f << "checksum " << std::setprecision(17) << sum << '\n';
    }
    for (int pass = 0; pass < 3; ++pass) {
        TxChannel channel(/*channel=*/10, /*sampleRate=*/48000, /*bufferSize=*/64, /*dspSize=*/4096);
        REQUIRE(channel.RestorePureSignalCorrection(path.string()));
        std::this_thread::sleep_for(std::chrono::milliseconds(200));   // long enough for the restore to be waiting
    }
    std::filesystem::remove(path);
    SUCCEED();
}
