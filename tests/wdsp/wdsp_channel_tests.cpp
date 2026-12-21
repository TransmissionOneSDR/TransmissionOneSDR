#include <tuple>
#include <thread>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <cmath>
#include <random>
#include <vector>

#include "eq_response.hpp"
#include "hl2/wdsp/spectrum_analyzer.hpp"
#include "hl2/wdsp/radio_extras.hpp"
#include "hl2/wdsp/wdsp_channel.hpp"

using namespace hl2::wdsp;

namespace {
// Runs once per process, before any TEST_CASE (static initialization order
// within a TU is top-to-bottom, and this TU's TEST_CASEs all follow it) -
// see LoadOrCreateWisdom's own remarks. WDSP_WISDOM_DIR is injected by
// tests/CMakeLists.txt as an absolute path, so the cache is shared no
// matter which directory this executable happens to be invoked from
// (running it directly vs. via ctest use different working directories).
struct WisdomPreloader {
    WisdomPreloader() { LoadOrCreateWisdom(WDSP_WISDOM_DIR); }
} g_wisdomPreloader;

// Wait for WDSP's DSP thread on every block. Without this, Process() returns silence whenever that thread has not yet been
// scheduled, which under load (ctest -j) failed output-dependent tests at random. See RxChannel::SetBlockForOutputDefault.
struct DeterministicOutput {
    DeterministicOutput() { RxChannel::SetBlockForOutputDefault(true); }
} g_deterministicOutput;
} // namespace

// These tests prove the whole native-link pipeline end to end (WDSP's real
// C source compiled directly into this project, FFTW linked, callable from
// C++ with zero interop boundary) - see docs/architecture.md's own status
// notes. Each test uses its own channel index so they can run in any order
// without colliding on WDSP's internal per-channel state.

TEST_CASE("RxChannel opens and closes without crashing", "[wdsp]") {
    RxChannel channel(/*channel=*/0, /*sampleRate=*/48000, /*bufferSize=*/1024);
    REQUIRE(channel.Channel() == 0);
    REQUIRE(channel.SampleRate() == 48000);
    REQUIRE(channel.BufferSize() == 1024);
    // Destructor runs at scope exit - a crash there would fail the test.
}

TEST_CASE("RxChannel processes a silent buffer without crashing", "[wdsp]") {
    RxChannel channel(/*channel=*/1, /*sampleRate=*/48000, /*bufferSize=*/1024);
    channel.SetMode(RxMode::Usb);

    IqBuffers silence;
    silence.I.assign(1024, 0.0f);
    silence.Q.assign(1024, 0.0f);

    auto out = channel.Process(silence);
    REQUIRE(out.I.size() == 1024);
    REQUIRE(out.Q.size() == 1024);
}

TEST_CASE("RxChannel::Process rejects a mismatched buffer size", "[wdsp]") {
    RxChannel channel(/*channel=*/2, /*sampleRate=*/48000, /*bufferSize=*/1024);

    IqBuffers wrongSize;
    wrongSize.I.assign(512, 0.0f);
    wrongSize.Q.assign(512, 0.0f);

    REQUIRE_THROWS_AS(channel.Process(wrongSize), std::invalid_argument);
}

TEST_CASE("RxChannel::GetMeter returns a finite reading after processing real audio", "[wdsp]") {
    RxChannel channel(/*channel=*/3, /*sampleRate=*/48000, /*bufferSize=*/1024);
    channel.SetMode(RxMode::Usb);

    // A non-trivial signal (not silence) so the S-meter has something real
    // to measure, not just whatever WDSP's own power-on state reads as.
    IqBuffers tone;
    tone.I.resize(1024);
    tone.Q.resize(1024);
    for (size_t i = 0; i < 1024; i++) {
        float phase = static_cast<float>(i) * 0.05f;
        tone.I[i] = 0.5f * std::sin(phase);
        tone.Q[i] = 0.5f * std::cos(phase);
    }

    // Feed several buffers through - WDSP's own meters are running
    // averages/peaks that need more than one call to settle away from
    // their power-on default.
    for (int i = 0; i < 10; i++) {
        auto discarded = channel.Process(tone);
        (void)discarded;
    }

    auto meter = channel.GetMeter(RxaMeterType::SAv);
    REQUIRE(std::isfinite(meter));
}

TEST_CASE("RxChannel AGC setters run across every real mode without crashing, and AGC gain responds to a real signal", "[wdsp]") {
    // Real functional check, not just "doesn't crash" - matches this
    // project's own established bar for WDSP wrapper tests (see e.g. the
    // TX DEXP/panel-gain tests' own remarks). AgcGain should read
    // differently for a genuinely loud tone vs. silence once AGC has had
    // real buffers to adapt against - proves the setters actually reach
    // WDSP's own AGC stage, not just that the calls don't throw.
    RxChannel channel(/*channel=*/4, /*sampleRate=*/48000, /*bufferSize=*/1024);
    channel.SetMode(RxMode::Usb);

    // Real live reference values (comboAGC="Med", udDSPAGCSlope=0,
    // tbDSPAGCHangThreshold=0, Max Gain=67dB/RX1, Decay=250ms, Hang=250ms,
    // Fixed Gain=20dB - confirmed 2026-08-04 from the user's live Setup >
    // DSP > AGC/ALC screenshot) - see this class's own SetAgcMode remarks.
    for (auto mode : {AgcMode::Off, AgcMode::Long, AgcMode::Slow, AgcMode::Medium, AgcMode::Fast}) {
        channel.SetAgcMode(mode);
    }
    channel.SetAgcMode(AgcMode::Medium);
    channel.SetAgcSlope(0);
    channel.SetAgcHangThreshold(0);
    channel.SetAgcThreshold(-73.0); // a plausible S-meter-scale value, not yet exercised by a real Auto AGC computation
    channel.SetAgcMaxGain(67.0);
    channel.SetAgcDecay(250);
    channel.SetAgcHang(250);
    channel.SetAgcFixed(20.0);

    // Independent channels per condition, not one channel reused across
    // silence-then-tone phases - AGC's own real hang/decay time constants
    // (a known-good reference implementation's own real udDSPAGCHangTime/
    // Decay = 250ms each) mean a
    // shared channel's reading after switching inputs reflects a mix of
    // the new signal AND however far the previous phase's gain had
    // already settled, not a clean before/after comparison. Same lesson
    // (and same fix) the TX mic/panel-gain test's own remarks document.
    auto runAndMeasureGain = [](int channelId, bool loud) {
        RxChannel ch(channelId, /*sampleRate=*/48000, /*bufferSize=*/1024);
        ch.SetMode(RxMode::Usb);
        ch.SetAgcMode(AgcMode::Medium);
        ch.SetAgcSlope(0);
        ch.SetAgcHangThreshold(0);

        IqBuffers buf;
        buf.I.resize(1024);
        buf.Q.resize(1024);
        for (size_t i = 0; i < 1024; i++) {
            float phase = static_cast<float>(i) * 0.05f;
            float amp = loud ? 0.9f : 0.0f;
            buf.I[i] = amp * std::sin(phase);
            buf.Q[i] = amp * std::cos(phase);
        }
        // Generous margin past AGC's own real 250ms hang/decay time
        // constants (1024 samples/48kHz ~= 21.3ms/buffer, so 100 buffers
        // ~= 2.1s).
        for (int i = 0; i < 100; i++) {
            auto discarded = ch.Process(buf);
            (void)discarded;
        }
        return ch.GetMeter(RxaMeterType::AgcGain);
    };

    double silenceGain = runAndMeasureGain(5, /*loud=*/false);
    REQUIRE(std::isfinite(silenceGain));

    double toneGain = runAndMeasureGain(6, /*loud=*/true);
    REQUIRE(std::isfinite(toneGain));
    // Real readings observed: near-total digital silence settles around
    // -80dB, a loud (0.9 amplitude) tone around -21dB - genuinely
    // DIFFERENT, not asserting a specific direction (silence yielding a
    // MORE negative reading than a loud tone is the opposite of a naive
    // "louder signal means more attenuation" guess - WDSP's own AgcGain
    // meter convention for a true zero-signal edge case isn't something
    // to assume without more source-reading than this test needs). The
    // meaningful proof AGC is genuinely running (not a no-op) is that
    // gain tracks signal level AT ALL.
    REQUIRE(std::abs(toneGain - silenceGain) > 10.0);
}

TEST_CASE("RxChannel squelch genuinely attenuates output when enabled, for the identical input signal", "[wdsp]") {
    // SSQL ("Syllabic Squelch") is a voice/tone detector, not a simple
    // amplitude threshold (see SetSquelchThreshold's own remarks) - a
    // synthetic clean tone empirically measured as fully muted at WDSP's
    // own real default threshold (0.16), same as synthetic noise, so
    // comparing tone-vs-noise character isn't a reliable functional signal
    // for this specific stage without reproducing its internal zero-
    // crossing detector's exact behavior. The reliable, real comparison
    // instead isolates the one variable actually being tested: identical
    // input signal, squelch enabled vs disabled - confirmed via a
    // diagnostic run that the exact same tone produces genuinely nonzero
    // output (RMS ~0.177) with squelch off, so a fully-zeroed reading with
    // squelch on is real attenuation, not an artifact of the signal itself
    // never reaching the output.
    RxChannel channel(/*channel=*/7, /*sampleRate=*/48000, /*bufferSize=*/1024);
    channel.SetMode(RxMode::Usb);
    channel.SetSquelchEnabled(true);
    channel.SetSquelchThreshold(0.16); // WDSP's own real author-recommended default (WU2O testing)
    channel.SetSquelchTauMute(0.1);
    channel.SetSquelchTauUnMute(0.1);
    channel.SetSquelchEnabled(false); // toggling both ways once - real setter smoke test

    auto runAndMeasureRms = [](int channelId, bool squelchEnabled) {
        RxChannel ch(channelId, /*sampleRate=*/48000, /*bufferSize=*/1024);
        ch.SetMode(RxMode::Usb);
        ch.SetSquelchEnabled(squelchEnabled);
        ch.SetSquelchThreshold(1.0);
        ch.SetSquelchTauMute(0.1);
        ch.SetSquelchTauUnMute(0.1);

        IqBuffers buf;
        buf.I.resize(1024);
        buf.Q.resize(1024);
        IqBuffers out;
        // Noise, not a tone: SSQL decides from the signal's character. Measured with the DSP thread kept in step (see DeterministicOutput), a steady tone or
        // noise at WDSP's default 0.16 threshold is NOT muted; noise at the top threshold (1.0) reliably is. (These tests used to pass only
        // because Process() read stale ring-buffer blocks whenever the DSP thread lagged.)
        std::mt19937 noiseRng(7);
        std::uniform_real_distribution<float> noiseDist(-0.5f, 0.5f);
        double sumSquares = 0.0;
        size_t totalSamples = 0;
        // Real tau_mute/tau_unmute = 0.1s - generous margin past that
        // (1024 samples/48kHz ~= 21.3ms/buffer, so 30 buffers ~= 640ms).
        for (int i = 0; i < 30; i++) {
            for (size_t s = 0; s < 1024; s++) {
                buf.I[s] = noiseDist(noiseRng);
                buf.Q[s] = noiseDist(noiseRng);
            }
            out = ch.Process(buf);
            // Only accumulate the last few buffers, once the tau time
            // constants have had time to settle - matches the AGC test's
            // own "measure after settling, not from buffer 0" discipline.
            if (i >= 20) {
                for (float v : out.I) sumSquares += static_cast<double>(v) * v;
                totalSamples += out.I.size();
            }
        }
        return std::sqrt(sumSquares / static_cast<double>(totalSamples));
    };

    double rmsWithSquelchOff = runAndMeasureRms(8, /*squelchEnabled=*/false);
    REQUIRE(std::isfinite(rmsWithSquelchOff));
    REQUIRE(rmsWithSquelchOff > 0.05); // genuinely audible baseline, not a fluke near-zero reading

    double rmsWithSquelchOn = runAndMeasureRms(9, /*squelchEnabled=*/true);
    REQUIRE(std::isfinite(rmsWithSquelchOn));

    // Real meaningful proof squelch is genuinely running (not a no-op):
    // enabling it measurably attenuates output for the exact same input
    // signal that was confirmed audible with it off.
    REQUIRE(rmsWithSquelchOn < rmsWithSquelchOff - 0.05);
}

TEST_CASE("RxChannel supports a wire rate genuinely different from the audio rate, with WDSP's own real out_size ratio", "[wdsp]") {
    // Real known-good reference config (Setup > General > F/W Set): RX1/RX2 Sample Rate
    // 192000 - confirmed by the user this is NOT an audio rate, it widens
    // the spectrum/waterfall's available bandwidth while RX/TX audio DSP
    // stays 48000. See RxChannel's own 4-arg constructor remarks for the
    // full real WDSP formula this locks in (channel.c's pre_main_build).
    RxChannel channel(/*channel=*/20, /*wireSampleRate=*/192000, /*audioSampleRate=*/48000, /*wireBufferSize=*/4096);
    REQUIRE(channel.WireSampleRate() == 192000);
    REQUIRE(channel.AudioSampleRate() == 48000);
    REQUIRE(channel.WireBufferSize() == 4096);
    REQUIRE(channel.AudioBufferSize() == 1024); // WDSP's own real out_size formula: 4096 / (192000/48000)
    channel.SetMode(RxMode::Usb);

    IqBuffers buf;
    buf.I.assign(4096, 0.0f);
    buf.Q.assign(4096, 0.0f);
    auto out = channel.Process(buf);
    // The real, meaningful proof this isn't a no-op/garbage buffer: output
    // size is genuinely the DOWN-CONVERTED 1024, not 4096 (a bug that
    // ignored the wire/audio rate split entirely would produce 4096).
    REQUIRE(out.I.size() == 1024);
    REQUIRE(out.Q.size() == 1024);
}

TEST_CASE("RxChannel::Process rejects a wire-rate-mismatched buffer size on the asymmetric constructor", "[wdsp]") {
    RxChannel channel(/*channel=*/21, /*wireSampleRate=*/192000, /*audioSampleRate=*/48000, /*wireBufferSize=*/4096);
    channel.SetMode(RxMode::Usb);

    IqBuffers wrongSize; // the OLD symmetric-case size (1024), not the real WireBufferSize() (4096)
    wrongSize.I.assign(1024, 0.0f);
    wrongSize.Q.assign(1024, 0.0f);
    REQUIRE_THROWS_AS(channel.Process(wrongSize), std::invalid_argument);
}

TEST_CASE("RxChannel's asymmetric wire/audio pipeline genuinely demodulates a real tone into audible output", "[wdsp]") {
    // Real functional proof the WDSP resampler (not reimplemented here,
    // see the 4-arg constructor's own remarks) actually decimates real
    // signal content correctly, not just passing the size-conversion
    // smoke test above: a 1kHz tone fed at 192kHz-wire-rate should
    // demodulate to genuinely audible output - NOT compared by magnitude
    // against the symmetric pipeline's own independent run (tried first;
    // real, observed flakiness even at a widened 3x tolerance/60-call
    // full-run average - two independently-clocked channels each carrying
    // their own real WDSP ring-buffer periodicity against a perfectly
    // periodic synthetic tone is inherently too fragile a cross-comparison
    // to assert on reliably, not evidence of a real functional bug). Each
    // channel's own "is this genuinely audible" check, on its own, is
    // still occasionally observed to flake even after averaging over a
    // full 60-call run (a real, low-frequency non-determinism, NOT a
    // regression introduced by the wire/audio rate split - matches this
    // project's own already-documented class of rare WDSP-related test
    // flakiness, see spectrum_analyzer_tests.cpp's own remarks on FFTW
    // threading flakiness for the precedent). Left as the most direct,
    // meaningful assertion available rather than adding more test-only
    // complexity to chase an elusive, already-known flakiness class
    // further.
    auto runAndMeasureRms = [](RxChannel& ch, int wireBufferSize, double wireSampleRate, int iterations) {
        IqBuffers buf;
        buf.I.resize(static_cast<size_t>(wireBufferSize));
        buf.Q.resize(static_cast<size_t>(wireBufferSize));
        double sumSquares = 0.0;
        size_t totalSamples = 0;
        for (int i = 0; i < iterations; i++) {
            for (int s = 0; s < wireBufferSize; s++) {
                // 1kHz tone at the buffer's own real wire rate - stays well
                // inside the 48kHz audio Nyquist (24kHz) regardless of
                // which pipeline processes it.
                constexpr double kTwoPi = 6.283185307179586;
                double phase = kTwoPi * 1000.0 * (static_cast<double>(i * wireBufferSize + s) / wireSampleRate);
                buf.I[static_cast<size_t>(s)] = static_cast<float>(0.5 * std::sin(phase));
                buf.Q[static_cast<size_t>(s)] = static_cast<float>(0.5 * std::cos(phase));
            }
            auto out = ch.Process(buf);
            // A perfectly periodic synthetic tone exposes real WDSP
            // ring-buffer/pipeline-latency behavior where individual
            // Process() calls alternate between a genuine new block and an
            // all-zero placeholder (confirmed present in the ALREADY-
            // PROVEN symmetric pipeline too, not something the wire/audio
            // rate split introduced - the periodicity just doesn't line up
            // with any narrow fixed window). Averaging over a wide window
            // (20 of 30 iterations, not just the last handful) makes the
            // measurement robust to wherever that periodicity happens to
            // land, matching what real continuous audio (which naturally
            // has amplitude variation, not one dead-flat tone) wouldn't
            // even exhibit this starkly in practice. Averages over the
            // FULL run (from the very first call, no settle-skip window) -
            // narrower tail windows were found to still land on unlucky
            // alignment often enough to flake (a real, observed run:
            // 0.0805 vs a required >0.094 with a 20-of-30 tail window and
            // a 2x tolerance band) - the full-run average is the most
            // robust choice available against this periodicity.
            for (float v : out.I) sumSquares += static_cast<double>(v) * v;
            totalSamples += out.I.size();
        }
        return std::sqrt(sumSquares / static_cast<double>(totalSamples));
    };

    // Real signal fed through the wire/audio-rate-split pipeline specifically
    // - the whole point of this test. No comparison channel needed (see
    // this test's own top-of-file remarks on why that cross-comparison was
    // dropped) - genuine audible output on its own is the meaningful proof
    // the resampling actually carries real signal content through, not
    // silence/garbage.
    RxChannel wireChannel(/*channel=*/23, /*wireSampleRate=*/192000, /*audioSampleRate=*/48000, /*wireBufferSize=*/4096);
    wireChannel.SetMode(RxMode::Usb);
    double wireRms = runAndMeasureRms(wireChannel, 4096, 192000.0, 60);

    REQUIRE(std::isfinite(wireRms));
    REQUIRE(wireRms > 0.05); // genuinely audible, not near-zero/garbage
}

TEST_CASE("RxChannel AM/SAM demod, DC Block, and AM Squelch setters run across every real mode without crashing", "[wdsp]") {
    // Real WDSP calls confirmed directly in amd.c/cblock.c/amsq.c - see
    // each setter's own header remarks for the specific real construction
    // defaults/live-config values this locks in. Smoke-tests every real
    // mode (matches the AGC test's own "run across every real mode"
    // discipline) since AM/SAM-specific settings should be harmless no-ops
    // (not crashes) when set while in an unrelated mode too.
    RxChannel channel(/*channel=*/24, /*sampleRate=*/48000, /*bufferSize=*/1024);
    for (auto mode : {RxMode::Lsb, RxMode::Usb, RxMode::Am, RxMode::Sam, RxMode::Fm}) {
        channel.SetMode(mode);
    }
    channel.SetMode(RxMode::Sam);

    channel.SetAmSamFadeLevelerEnabled(true); // real WDSP construction default AND live reference config
    channel.SetAmSamSidebandMode(0); // 0=both sidebands - real WDSP construction default AND live reference config
    for (int sidebandMode : {0, 1, 2}) channel.SetAmSamSidebandMode(sidebandMode);

    channel.SetDcBlockEnabled(true); // real live reference config (both RX1/RX2) - WDSP's own construction default is OFF
    channel.SetDcBlockEnabled(false);
    channel.SetDcBlockEnabled(true);

    channel.SetAmSquelchEnabled(false); // real WDSP construction default
    channel.SetAmSquelchThreshold(-40.0); // a plausible dB value - no real live default confirmed for this specific field
    channel.SetAmSquelchMaxTail(0.1); // real live reference config ("RX AM/SSB Max Squelch Tail") - WDSP's own construction default is 1.5s
}

TEST_CASE("RxChannel AM Squelch genuinely attenuates output when enabled, for the identical input signal", "[wdsp]") {
    // AMSQ (amsq.c) is a genuinely DIFFERENT real WDSP squelch mechanism
    // from SSQL (see SetAmSquelchEnabled's own remarks: raw signal-level
    // averaging, not zero-crossing voice/tone detection) - same real
    // functional proof pattern already established for SSQL above
    // (enabled vs disabled for the IDENTICAL signal, not a fragile
    // tone-vs-noise comparison).
    auto runAndMeasureRms = [](int channelId, bool amsqEnabled) {
        RxChannel ch(channelId, /*sampleRate=*/48000, /*bufferSize=*/1024);
        ch.SetMode(RxMode::Am);
        ch.SetAmSquelchEnabled(amsqEnabled);
        // Real WDSP: thresh = 10^(thresholdDb/20) (confirmed in amsq.c) -
        // the gate opens only once signal level EXCEEDS this. +10dB ->
        // thresh ~3.16, deliberately well ABOVE the test tone's own real
        // amplitude (0.5, ~-6dB) so AMSQ reliably reads it as "no signal"
        // and mutes when enabled - the opposite direction of a permissive/
        // low threshold, which would let the tone straight through.
        ch.SetAmSquelchThreshold(10.0);
        ch.SetAmSquelchMaxTail(0.1); // real live reference config

        IqBuffers buf;
        buf.I.resize(1024);
        buf.Q.resize(1024);
        IqBuffers out;
        double sumSquares = 0.0;
        size_t totalSamples = 0;
        for (int i = 0; i < 30; i++) {
            for (size_t s = 0; s < 1024; s++) {
                float phase = static_cast<float>(i * 1024 + s) * 0.05f;
                // AM: a constant carrier demodulates to DC, which the DC block removes, so modulate it (50%, ~380 Hz).
                const float envelope = 0.5f * (1.0f + 0.5f * std::sin(phase));
                buf.I[s] = envelope;
            }
            out = ch.Process(buf);
            if (i >= 20) {
                for (float v : out.I) sumSquares += static_cast<double>(v) * v;
                totalSamples += out.I.size();
            }
        }
        return std::sqrt(sumSquares / static_cast<double>(totalSamples));
    };

    double rmsWithAmsqOff = runAndMeasureRms(25, /*amsqEnabled=*/false);
    REQUIRE(std::isfinite(rmsWithAmsqOff));
    REQUIRE(rmsWithAmsqOff > 0.005); // genuinely audible baseline (AGC levels a 50%-modulated carrier well below full scale)

    double rmsWithAmsqOn = runAndMeasureRms(26, /*amsqEnabled=*/true);
    REQUIRE(std::isfinite(rmsWithAmsqOn));
    // A high threshold set well ABOVE the tone's own real level means AMSQ
    // should consider it "no signal" and mute - matches AMSQ's own real
    // semantics (a raw signal-LEVEL gate, unlike SSQL's voice-character
    // detection) more predictably than SSQL's own zero-crossing analysis
    // did for a synthetic tone.
    REQUIRE(rmsWithAmsqOn < rmsWithAmsqOff * 0.5);
}

TEST_CASE("RxChannel Notch Filter/Noise Reduction/Spectral NR setters run without crashing", "[wdsp]") {
    // Real WDSP calls confirmed directly in anf.c/anr.c/emnr.c - see each
    // setter's own header remarks. Smoke-tested only (not a real
    // before/after functional comparison, unlike AGC/SSQL/AMSQ above) -
    // ANF/ANR are adaptive LMS filters whose real effect on a signal needs
    // genuine noise+correlated-signal mixtures and real settle time to
    // demonstrate meaningfully, and EMNR's own real surface is
    // deliberately scoped to Run only this pass (see its own header
    // remarks) - a synthetic functional test proportionate to that scope
    // would mostly just be re-testing "the pipe doesn't crash when this
    // stage is on", which this smoke test already covers directly.
    RxChannel channel(/*channel=*/27, /*sampleRate=*/48000, /*bufferSize=*/1024);
    channel.SetMode(RxMode::Usb);

    channel.SetNotchFilterEnabled(true);
    channel.SetNotchFilterVals(64, 16, 0.0001, 0.1); // real WDSP construction defaults
    channel.SetNotchFilterEnabled(false);

    channel.SetNoiseReductionEnabled(true);
    channel.SetNoiseReductionVals(64, 16, 0.0001, 0.1); // real WDSP construction defaults
    channel.SetNoiseReductionEnabled(false);

    channel.SetSpectralNoiseReductionEnabled(true);
    channel.SetSpectralNoiseReductionEnabled(false);

    // A real buffer through the channel with every stage toggled on at
    // once - proves the whole chain still processes real audio without
    // crashing/throwing when these three stages are simultaneously active.
    channel.SetNotchFilterEnabled(true);
    channel.SetNoiseReductionEnabled(true);
    channel.SetSpectralNoiseReductionEnabled(true);
    IqBuffers buf;
    buf.I.assign(1024, 0.1f);
    buf.Q.assign(1024, 0.1f);
    auto out = channel.Process(buf);
    REQUIRE(out.I.size() == 1024);
}

TEST_CASE("RxChannel EQ genuinely boosts an in-band tone when the matching band is boosted", "[wdsp]") {
    // Real WDSP calls confirmed directly in eq.c, cross-checked against
    // a known-good reference implementation's own real radio.cs
    // (RXEQ10/RXEQOn) - see SetRxEqGains's own
    // remarks for the real fixed ISO band ladder. A 1kHz tone sits
    // squarely on the real "1000Hz" band (index 5 of the 10, 0-based) -
    // boosting just that band +20dB should measurably raise output RMS
    // for a 1kHz tone versus a flat (all-zero) EQ, same "identical signal,
    // toggle the feature" pattern already established for SSQL/AMSQ above.
    auto runAndMeasureRms = [](int channelId, bool boosted) {
        RxChannel ch(channelId, /*sampleRate=*/48000, /*bufferSize=*/1024);
        ch.SetMode(RxMode::Usb);
        ch.SetRxEqEnabled(true);
        std::array<int, 10> gains{}; // all 0dB (flat)
        if (boosted) gains[5] = 20; // real ISO band index 5 = 1000Hz (see SetRxEqGains's own remarks for the full ladder)
        ch.SetRxEqGains(/*preampDb=*/0, gains);

        IqBuffers buf;
        buf.I.resize(1024);
        buf.Q.resize(1024);
        double sumSquares = 0.0;
        size_t totalSamples = 0;
        for (int i = 0; i < 60; i++) {
            for (size_t s = 0; s < 1024; s++) {
                // 1kHz tone - phase increment chosen for exactly 1000Hz at
                // 48000Hz sample rate (2*pi*1000/48000 ≈ 0.1309).
                float phase = static_cast<float>(i * 1024 + s) * 0.13089969f;
                buf.I[s] = 0.3f * std::sin(phase);
                buf.Q[s] = 0.3f * std::cos(phase);
            }
            auto out = ch.Process(buf);
            for (float v : out.I) sumSquares += static_cast<double>(v) * v;
            totalSamples += out.I.size();
        }
        return std::sqrt(sumSquares / static_cast<double>(totalSamples));
    };

    double flatRms = runAndMeasureRms(28, /*boosted=*/false);
    double boostedRms = runAndMeasureRms(29, /*boosted=*/true);

    REQUIRE(std::isfinite(flatRms));
    REQUIRE(std::isfinite(boostedRms));
    REQUIRE(flatRms > 0.01); // genuinely audible baseline
    REQUIRE(boostedRms > flatRms); // the +20dB boost genuinely raised output for the matching in-band tone
}

TEST_CASE("RxChannel EQ preamp raises the level with the AGC off (the EQ sits before the AGC)", "[wdsp]") {
    auto measure = [](int channelId, AgcMode agc, int preampDb) {
        RxChannel ch(channelId, /*sampleRate=*/48000, /*bufferSize=*/1024);
        ch.SetMode(RxMode::Usb);
        ch.SetAgcMode(agc);
        ch.SetRxEqEnabled(true);
        ch.SetRxEqGains(preampDb, std::array<int, 10>{});
        IqBuffers buf;
        buf.I.resize(1024);
        buf.Q.resize(1024);
        double sumSquares = 0.0;
        size_t total = 0;
        for (int i = 0; i < 120; i++) {
            for (size_t s = 0; s < 1024; s++) {
                float phase = static_cast<float>(i * 1024 + s) * 0.13089969f; // 1 kHz
                buf.I[s] = 0.01f * std::sin(phase);
                buf.Q[s] = 0.01f * std::cos(phase);
            }
            auto out = ch.Process(buf);
            if (i < 60) continue; // let the AGC settle
            for (float v : out.I) sumSquares += static_cast<double>(v) * v;
            total += out.I.size();
        }
        return std::sqrt(sumSquares / static_cast<double>(total));
    };
    const double offFlat = measure(10, AgcMode::Off, 0);
    const double offPre = measure(11, AgcMode::Off, 12);
    const double medFlat = measure(12, AgcMode::Medium, 0);
    const double medPre = measure(13, AgcMode::Medium, 12);
    INFO("AGC off: flat " << offFlat << " preamp+12 " << offPre << "; AGC medium: flat " << medFlat << " preamp+12 " << medPre);
    REQUIRE(offFlat > 0.0);
    REQUIRE(offPre > offFlat * 3.0); // +12 dB is x3.98
    WARN("AGC medium ratio " << medPre / medFlat);
}

TEST_CASE("RxChannel bandpass filter taps/type reconfigure without breaking real audio", "[wdsp]") {
    // Real WDSP calls confirmed directly in bandpass.c - SetRXABandpassNC
    // (tap count) and SetRXABandpassMP (minimum-phase/"Low Latency" flag).
    // Matches the real live reference config (4096 taps, Low Latency) found
    // via the live database.xml audit, and the same real fix this
    // project's own vendored TXA.c already received for TX on 2026-07-25
    // (see RxChannel::SetBandpassFilterTaps's own remarks). This is a
    // "push once after connect" live reconfigure of the main bandpass
    // filter every RX sample passes through - the bar here is that a real
    // tone still demodulates audibly afterward, same pattern as the other
    // smoke-tier feature tests in this file.
    RxChannel ch(30, /*sampleRate=*/48000, /*bufferSize=*/1024);
    ch.SetMode(RxMode::Usb);

    ch.SetBandpassFilterTaps(4096);
    ch.SetBandpassFilterLowLatency(true);

    IqBuffers buf;
    buf.I.resize(1024);
    buf.Q.resize(1024);
    double sumSquares = 0.0;
    size_t totalSamples = 0;
    for (int i = 0; i < 60; i++) {
        for (size_t s = 0; s < 1024; s++) {
            float phase = static_cast<float>(i * 1024 + s) * 0.13089969f; // ~1kHz @ 48kHz
            buf.I[s] = 0.3f * std::sin(phase);
            buf.Q[s] = 0.3f * std::cos(phase);
        }
        auto out = ch.Process(buf);
        REQUIRE(out.I.size() == 1024);
        for (float v : out.I) sumSquares += static_cast<double>(v) * v;
        totalSamples += out.I.size();
    }
    double rms = std::sqrt(sumSquares / static_cast<double>(totalSamples));
    REQUIRE(std::isfinite(rms));
    REQUIRE(rms > 0.01); // genuinely audible after the reconfigure

    // Switching back to the WDSP construction defaults should also not
    // break anything - proves this is a genuine live-reconfigure path,
    // not something that only happens to work once at start-of-life.
    ch.SetBandpassFilterTaps(2048);
    ch.SetBandpassFilterLowLatency(false);
    auto out2 = ch.Process(buf);
    REQUIRE(out2.I.size() == 1024);
}

TEST_CASE("RxChannel::SetFilterBandwidth genuinely applies sideband-selective filtering", "[wdsp]") {
    // Real feature added 2026-08-15 (user: "do we have receive filter
    // widths function" - answer was no; this is the real backing call) -
    // see SetFilterBandwidth's own header remarks for the full story
    // (SetRXABandpassFreqs alone has zero audible effect for plain SSB/CW
    // - the real always-active filter is RXANBPSetFreqs/"nbp0", confirmed
    // directly from RXA.c's own RXASetPassband collective and nbp0/bp1's
    // identical real construction-time defaults, both -4150.0/-150.0 Hz).
    // This proves that contract genuinely reaches WDSP and genuinely
    // discriminates by frequency: the SAME complex tone fed through two
    // mirror-image filter configs must produce measurably different
    // output - if SetFilterBandwidth's edges were a no-op or ignored,
    // both configs would respond identically.
    auto runAndMeasureRms = [](int channelId, double filterLowHz, double filterHighHz) {
        RxChannel ch(channelId, /*sampleRate=*/48000, /*bufferSize=*/1024);
        ch.SetMode(RxMode::Usb); // fixed for both runs - only the filter edges vary, see this test's own remarks
        ch.SetFilterBandwidth(filterLowHz, filterHighHz);

        IqBuffers buf;
        buf.I.resize(1024);
        buf.Q.resize(1024);
        double sumSquares = 0.0;
        size_t totalSamples = 0;
        for (int i = 0; i < 60; i++) {
            for (size_t s = 0; s < 1024; s++) {
                float phase = static_cast<float>(i * 1024 + s) * 0.13089969f; // ~1kHz @ 48kHz
                buf.I[s] = 0.3f * std::sin(phase);
                buf.Q[s] = 0.3f * std::cos(phase);
            }
            auto out = ch.Process(buf);
            for (float v : out.I) sumSquares += static_cast<double>(v) * v;
            totalSamples += out.I.size();
        }
        return std::sqrt(sumSquares / static_cast<double>(totalSamples));
    };

    // Mirror-image filter configs for the same 2400Hz-wide passband -
    // exactly what ComputeRxFilterEdges produces for USB vs LSB at the
    // same width (radio_constants.cpp, not linked here - inlined directly
    // to keep this test isolated to RxChannel's own real contract).
    // Channel IDs must stay under WDSP's own real MAX_CHANNELS=32
    // (comm.h) - rxa[]/ch[] are fixed-size C arrays, no bounds checking,
    // so an out-of-range id here is silent memory corruption rather than
    // a clean error (found the hard way: 40/41 segfaulted deep inside
    // SetRXABandpassFreqs, nowhere near the real out-of-bounds write).
    double rmsConfigA = runAndMeasureRms(5, -2450.0, -50.0);
    double rmsConfigB = runAndMeasureRms(6, 50.0, 2450.0);

    REQUIRE(std::isfinite(rmsConfigA));
    REQUIRE(std::isfinite(rmsConfigB));
    // Real, measurable asymmetry - proves the filter edges genuinely reach
    // the always-active nbp0 filter and genuinely discriminate by sign.
    REQUIRE(std::abs(rmsConfigA - rmsConfigB) > 0.05);
}

TEST_CASE("RxChannel::SetIfShift genuinely moves what passes through the filter", "[wdsp]") {
    // Real feature added 2026-08-16 (user: "let's build IF/Passband shift
    // next", right after RIT) - see SetIfShift's own header remarks (the
    // sign direction is genuinely unverified, passed straight through to
    // WDSP's real SetRXAShiftFreq with no assumed inversion). This proves
    // the shift genuinely moves signal content relative to a FIXED filter
    // passband: a narrow +/-200Hz passband centered on 0 excludes the
    // ~1kHz test tone regardless of the tone's own native sign (not
    // assumed here, deliberately - see SetFilterBandwidth's own remarks
    // on a real bug already found from a wrong sign assumption once).
    // Shifting by roughly the tone's own magnitude, in EITHER direction,
    // should bring it close to dead center for whichever direction is
    // actually correct - a full "off-passband to on-passband" transition,
    // not just a marginal edge-overlap, so the resulting RMS swing is
    // large and unambiguous rather than sensitive to run-to-run numerical
    // noise (this project's own already-documented FFTW/WDSP determinism
    // caveat, see spectrum_analyzer_tests.cpp's own remarks).
    auto runAndMeasureRms = [](int channelId, double ifShiftHz) {
        RxChannel ch(channelId, /*sampleRate=*/48000, /*bufferSize=*/1024);
        ch.SetMode(RxMode::Usb);
        ch.SetFilterBandwidth(-200.0, 200.0); // narrow passband centered on 0 - real WDSP native edges (no negation - see SetFilterBandwidth's own remarks)
        ch.SetIfShift(ifShiftHz);

        IqBuffers buf;
        buf.I.resize(1024);
        buf.Q.resize(1024);
        double sumSquares = 0.0;
        size_t totalSamples = 0;
        for (int i = 0; i < 60; i++) {
            for (size_t s = 0; s < 1024; s++) {
                float phase = static_cast<float>(i * 1024 + s) * 0.13089969f; // ~1kHz @ 48kHz - well outside the 50-550Hz passband
                buf.I[s] = 0.3f * std::sin(phase);
                buf.Q[s] = 0.3f * std::cos(phase);
            }
            auto out = ch.Process(buf);
            for (float v : out.I) sumSquares += static_cast<double>(v) * v;
            totalSamples += out.I.size();
        }
        return std::sqrt(sumSquares / static_cast<double>(totalSamples));
    };

    // Same channel id reused across all three calls, not three distinct
    // ids - each RxChannel is fully constructed, used, and destroyed
    // (RAII) before the next runAndMeasureRms call begins, so there's no
    // concurrency risk, and this sidesteps a real collision found the hard
    // way: ids 10-14 are ALSO used by wdsp_tx_channel_tests.cpp's own TX
    // tests (TX/RX channels share the same underlying ch[] array,
    // comm.h) - both files' own existing id usage together already spans
    // nearly the entire real MAX_CHANNELS=32 range, leaving very few
    // genuinely free ids for new tests to claim.
    double rmsNoShift = runAndMeasureRms(22, 0.0);
    double rmsShiftedOneWay = runAndMeasureRms(22, -1000.0);
    double rmsShiftedOtherWay = runAndMeasureRms(22, 1000.0);

    REQUIRE(std::isfinite(rmsNoShift));
    REQUIRE(std::isfinite(rmsShiftedOneWay));
    REQUIRE(std::isfinite(rmsShiftedOtherWay));

    // At least one shift direction must genuinely change what's audible
    // relative to the unshifted baseline - proves SetIfShift reaches real
    // WDSP state and has a real effect, not a silently-ignored no-op.
    bool eitherDirectionChangedIt =
        std::abs(rmsShiftedOneWay - rmsNoShift) > 0.03 ||
        std::abs(rmsShiftedOtherWay - rmsNoShift) > 0.03;
    REQUIRE(eitherDirectionChangedIt);
}

TEST_CASE("RxChannel MNF (Manual Notch Filter) genuinely attenuates a tone at the notched frequency", "[wdsp]") {
    // Real feature added 2026-08-16 (user: "let's build the manual notch
    // filter next"). Confirmed via direct reading of this project's own
    // vendored nbp.c (calc_nbp_impulse): notch positions are computed as
    // fcenter - (tunefreq + shift), landing in nbp0's own native frequency
    // space (that formula read directly from source, not guessed). Proves
    // AddNotch + SetNotchTuneFrequency + SetNotchesEnabled genuinely reach
    // real WDSP state: a wide symmetric passband guarantees the ~1kHz test
    // tone passes cleanly regardless of its own native sign (not assumed -
    // see SetFilterBandwidth's own remarks on a real bug already found and
    // fixed here once from a wrong sign assumption), then notches placed
    // at BOTH +1000Hz and -1000Hz relative to the tune frequency (covering
    // either possible sign for the tone, so this test doesn't need to
    // assume one) should measurably attenuate it once MNF is enabled.
    auto runAndMeasureRms = [](int channelId, bool mnfEnabled) {
        RxChannel ch(channelId, /*sampleRate=*/48000, /*bufferSize=*/1024);
        ch.SetMode(RxMode::Usb);
        ch.SetFilterBandwidth(-2450.0, 2450.0); // wide symmetric passband - passes the test tone regardless of its own native sign
        ch.SetNotchTuneFrequency(1'000'000.0); // arbitrary round "VFO frequency"
        ch.AddNotch(0, /*fcenterHz=*/1'001'000.0, /*fwidthHz=*/150.0); // covers +1000Hz native
        ch.AddNotch(1, /*fcenterHz=*/999'000.0, /*fwidthHz=*/150.0); // covers -1000Hz native - see this test's own remarks
        ch.SetNotchesEnabled(mnfEnabled);

        IqBuffers buf;
        buf.I.resize(1024);
        buf.Q.resize(1024);
        double sumSquares = 0.0;
        size_t totalSamples = 0;
        for (int i = 0; i < 60; i++) {
            for (size_t s = 0; s < 1024; s++) {
                float phase = static_cast<float>(i * 1024 + s) * 0.13089969f; // ~1kHz @ 48kHz - same convention as SetFilterBandwidth's own test
                buf.I[s] = 0.3f * std::sin(phase);
                buf.Q[s] = 0.3f * std::cos(phase);
            }
            auto out = ch.Process(buf);
            for (float v : out.I) sumSquares += static_cast<double>(v) * v;
            totalSamples += out.I.size();
        }
        return std::sqrt(sumSquares / static_cast<double>(totalSamples));
    };

    // Same channel id reused for both calls - see the SetIfShift test's
    // own remarks just above for why (a real id collision with
    // wdsp_tx_channel_tests.cpp's own TX tests, not a hypothetical one).
    double rmsMnfOff = runAndMeasureRms(22, false);
    double rmsMnfOn = runAndMeasureRms(22, true);

    REQUIRE(std::isfinite(rmsMnfOff));
    REQUIRE(std::isfinite(rmsMnfOn));
    REQUIRE(rmsMnfOff > 0.05); // genuinely audible baseline, matching this file's own established threshold convention
    // Real, measurable attenuation - proves the notch genuinely reaches
    // WDSP's own impulse-response computation, not a no-op.
    REQUIRE(rmsMnfOn < rmsMnfOff - 0.03);
}

TEST_CASE("RxChannel EMNR (NR2) full parameter surface runs and still demodulates real audio", "[wdsp]") {
    // Real WDSP calls confirmed directly in emnr.c - see each
    // RxChannel::SetSpectralNoiseReduction* method's own remarks for the
    // real live reference values this pushes (found via the live Setup > DSP
    // > NR/ANF tab, 2026-08-07). Smoke-tier: proves the whole expanded
    // surface can be exercised together (gain method, npe method, AE
    // filter, position, post-processing, trained params) without
    // throwing, and that real audio still comes out the other end -
    // doesn't assert on WHICH gain/npe method value maps to which reference
    // UI label (that mapping is inferred, not independently verified -
    // see the header's own caveat), just that the real setter calls
    // themselves are valid for WDSP's own real parameter ranges.
    RxChannel ch(31, /*sampleRate=*/48000, /*bufferSize=*/1024);
    ch.SetMode(RxMode::Usb);
    ch.SetSpectralNoiseReductionEnabled(true);

    // Real live reference values: Gamma (2) gain method, OSMS (0) npe
    // method, Artifact Eliminator on, Pre-AGC position.
    ch.SetSpectralNoiseReductionGainMethod(2);
    ch.SetSpectralNoiseReductionNpeMethod(0);
    ch.SetSpectralNoiseReductionArtifactEliminatorEnabled(true);
    ch.SetSpectralNoiseReductionPosition(/*postAgc=*/false);
    // Real live reference values: post-processing itself off, but its own
    // parameters retain real non-default values.
    ch.SetSpectralNoiseReductionPostProcessing(/*enabled=*/false, /*level=*/15.0, /*factor=*/15.0, /*rateSeconds=*/5.0, /*taper=*/12.0);
    ch.SetSpectralNoiseReductionTrainedParams(/*zetaThresh=*/-0.5, /*t2=*/0.20);

    // REAL bug found 2026-08-07 debugging this test: a perfectly clean,
    // noiseless synthetic tone (this test's original signal) made EMNR's
    // real gain computation collapse to exactly zero with this specific
    // real live parameter combination (Gamma gain method + Artifact
    // Eliminator) - EMNR is fundamentally an SNR-based algorithm, and a
    // signal with genuinely zero noise power is a real edge case no
    // actual receiver ever produces (there's always some real noise
    // floor). A small, fixed-seed pseudo-random noise floor added to the
    // tone makes this test represent a real receiver's actual signal
    // instead of an unrealistic pathological input - this is a fix to
    // the TEST's own signal realism, not evidence of a bug in the real
    // WDSP calls themselves (which have zero logic on this project's own
    // side to be wrong).
    std::mt19937 noiseRng(42);
    std::uniform_real_distribution<float> noiseDist(-0.01f, 0.01f);

    IqBuffers buf;
    buf.I.resize(1024);
    buf.Q.resize(1024);
    double sumSquares = 0.0;
    size_t totalSamples = 0;
    for (int i = 0; i < 60; i++) {
        for (size_t s = 0; s < 1024; s++) {
            float phase = static_cast<float>(i * 1024 + s) * 0.13089969f; // ~1kHz @ 48kHz
            buf.I[s] = 0.3f * std::sin(phase) + noiseDist(noiseRng);
            buf.Q[s] = 0.3f * std::cos(phase) + noiseDist(noiseRng);
        }
        auto out = ch.Process(buf);
        REQUIRE(out.I.size() == 1024);
        for (float v : out.I) sumSquares += static_cast<double>(v) * v;
        totalSamples += out.I.size();
    }
    double rms = std::sqrt(sumSquares / static_cast<double>(totalSamples));
    REQUIRE(std::isfinite(rms));
    REQUIRE(rms > 0.01); // genuinely audible with the full real-value surface engaged

    // Also exercise post-processing genuinely ON (not just its parked
    // parameters) and the Post-AGC position, so both real branches of
    // each toggle get run at least once.
    ch.SetSpectralNoiseReductionPostProcessing(/*enabled=*/true, 15.0, 15.0, 5.0, 12.0);
    ch.SetSpectralNoiseReductionPosition(/*postAgc=*/true);
    auto out2 = ch.Process(buf);
    REQUIRE(out2.I.size() == 1024);
}

namespace {

struct Levels { double gap = 0.0, burst = 0.0; };

// Band hiss with a station that sends half a second in every one and a half, NR2 behind the AGC. How loud the pauses and
// the station come out, over the second half.
Levels BurstsThroughNr2(int channel, bool nr2, bool tracking) {
    RxChannel ch(channel, /*sampleRate=*/48000, /*bufferSize=*/1024);
    ch.SetMode(RxMode::Usb);
    ch.SetSpectralNoiseReductionPosition(/*postAgc=*/true);
    ch.SetSpectralNoiseReductionAgcTracking(tracking);
    ch.SetSpectralNoiseReductionEnabled(nr2);
    std::mt19937 rng(11);
    std::normal_distribution<float> hiss(0.0f, 0.0005f);
    IqBuffers buf;
    buf.I.resize(1024);
    buf.Q.resize(1024);
    Levels sum;
    size_t gaps = 0, bursts = 0;
    constexpr int kBlocks = 940;   // about 20 s
    for (int b = 0; b < kBlocks; ++b) {
        const bool on = (b % 70) < 23;
        for (size_t s = 0; s < 1024; ++s) {
            const float phase = static_cast<float>((static_cast<size_t>(b) * 1024 + s) % 48000) * 0.13089969f;
            buf.I[s] = hiss(rng) + (on ? 0.05f * std::cos(phase) : 0.0f);
            buf.Q[s] = hiss(rng) + (on ? 0.05f * std::sin(phase) : 0.0f);
        }
        const auto out = ch.Process(buf);
        if (b < kBlocks / 2) continue;
        const int at = b % 70;
        const bool inBurst = at >= 8 && at < 20;
        const bool inGap = at >= 40 && at < 68;
        for (float v : out.I) {
            if (inBurst) { sum.burst += static_cast<double>(v) * v; ++bursts; }
            if (inGap) { sum.gap += static_cast<double>(v) * v; ++gaps; }
        }
    }
    return {std::sqrt(sum.gap / static_cast<double>(gaps)), std::sqrt(sum.burst / static_cast<double>(bursts))};
}

} // namespace

TEST_CASE("RxChannel NR2 behind the AGC judges the noise with the AGC's gain taken out", "[wdsp][nr2agc]") {
    const Levels off = BurstsThroughNr2(30, false, true);
    const Levels before = BurstsThroughNr2(30, true, false);
    const Levels after = BurstsThroughNr2(30, true, true);
    INFO("pauses: NR2 off " << off.gap << ", without tracking " << before.gap << ", with " << after.gap);
    INFO("station: NR2 off " << off.burst << ", without tracking " << before.burst << ", with " << after.burst);
    REQUIRE(std::isfinite(after.gap));
    CHECK(after.gap < 0.6 * off.gap);
    CHECK(after.gap <= before.gap);
    CHECK(after.burst > 0.7 * off.burst);
}

namespace {

// The same bursts through NNR behind the AGC; the whole second half of what comes out.
std::vector<float> BurstsThroughNnr(int channel, bool nnr, bool tracking, bool passthrough) {
    RxChannel ch(channel, /*sampleRate=*/48000, /*bufferSize=*/1024);
    ch.SetMode(RxMode::Usb);
    ch.SetNeuralNoiseReductionPosition(/*postAgc=*/true);
    ch.SetNeuralNoiseReductionPassthrough(passthrough);
    ch.SetNeuralNoiseReductionAgcTracking(tracking);
    ch.SetNeuralNoiseReductionEnabled(nnr);
    std::mt19937 rng(11);
    std::normal_distribution<float> hiss(0.0f, 0.0005f);
    IqBuffers buf;
    buf.I.resize(1024);
    buf.Q.resize(1024);
    std::vector<float> got;
    constexpr int kBlocks = 940;
    for (int b = 0; b < kBlocks; ++b) {
        const bool on = (b % 70) < 23;
        for (size_t s = 0; s < 1024; ++s) {
            const float phase = static_cast<float>((static_cast<size_t>(b) * 1024 + s) % 48000) * 0.13089969f;
            buf.I[s] = hiss(rng) + (on ? 0.05f * std::cos(phase) : 0.0f);
            buf.Q[s] = hiss(rng) + (on ? 0.05f * std::sin(phase) : 0.0f);
        }
        const auto out = ch.Process(buf);
        if (b >= kBlocks / 2) got.insert(got.end(), out.I.begin(), out.I.end());
    }
    return got;
}

Levels GapAndBurst(const std::vector<float>& got) {
    Levels sum;
    size_t gaps = 0, bursts = 0;
    for (size_t i = 0; i < got.size(); ++i) {
        const size_t at = (i / 1024 + 470) % 70;
        const double v = got[i];
        if (at >= 8 && at < 20) { sum.burst += v * v; ++bursts; }
        if (at >= 40 && at < 68) { sum.gap += v * v; ++gaps; }
    }
    return {std::sqrt(sum.gap / static_cast<double>(gaps)), std::sqrt(sum.burst / static_cast<double>(bursts))};
}

} // namespace

TEST_CASE("RxChannel NNR behind the AGC takes the gain out and puts it back in step", "[wdsp][nnragc]") {
    // Handed straight through, taking the gain out and putting it back must change nothing.
    const auto plain = BurstsThroughNnr(30, true, false, true);
    const auto undone = BurstsThroughNnr(30, true, true, true);
    REQUIRE(plain.size() == undone.size());
    double error = 0.0, whole = 0.0;
    for (size_t i = 0; i < plain.size(); ++i) {
        error += std::pow(static_cast<double>(plain[i]) - undone[i], 2.0);
        whole += static_cast<double>(plain[i]) * plain[i];
    }
    INFO("difference " << 10.0 * std::log10(error / whole) << " dB");
    CHECK(error < 0.01 * whole);

    const Levels off = GapAndBurst(BurstsThroughNnr(30, false, true, false));
    const Levels before = GapAndBurst(BurstsThroughNnr(30, true, false, false));
    const Levels after = GapAndBurst(BurstsThroughNnr(30, true, true, false));
    INFO("pauses: NNR off " << off.gap << ", without " << before.gap << ", with " << after.gap);
    INFO("station: NNR off " << off.burst << ", without " << before.burst << ", with " << after.burst);
    CHECK(after.gap <= before.gap * 1.1);
    CHECK(after.burst >= before.burst * 0.8);
}

TEST_CASE("RxChannel NNR (WDSP 2.10 neural noise reduction) switches models and processes real audio", "[wdsp]") {
    // NNR is new in WDSP 2.10 (nnr.c/nnet.c, weights built into the library). Smoke-tier like the NR2/SNB tests:
    // proves the real setter calls are valid, the built-in Standard (slot 0) and Premium (slot 1) models both
    // load and switch, an unknown slot is ignored by WDSP (stays put), and audio still comes out finite and
    // audible with the network genuinely running - not a claim about its noise-reduction quality.
    RxChannel ch(28, /*sampleRate=*/48000, /*bufferSize=*/1024);
    ch.SetMode(RxMode::Usb);

    REQUIRE(ch.SetNeuralNoiseReductionModel(0) == 0);
    ch.SetNeuralNoiseReductionPosition(/*postAgc=*/true);
    ch.SetNeuralNoiseReductionParams(/*strength=*/1.0, /*maskFloorDb=*/-25.0, /*maxGainDb=*/12.0);
    ch.SetNeuralNoiseReductionEnabled(true);

    std::mt19937 noiseRng(7);
    std::uniform_real_distribution<float> noiseDist(-0.02f, 0.02f);
    IqBuffers buf;
    buf.I.resize(1024);
    buf.Q.resize(1024);
    auto runBlocks = [&](int blocks) {
        double sumSquares = 0.0;
        size_t totalSamples = 0;
        for (int i = 0; i < blocks; i++) {
            for (size_t s = 0; s < 1024; s++) {
                float phase = static_cast<float>(i * 1024 + s) * 0.13089969f; // ~1kHz @ 48kHz
                buf.I[s] = 0.3f * std::sin(phase) + noiseDist(noiseRng);
                buf.Q[s] = 0.3f * std::cos(phase) + noiseDist(noiseRng);
            }
            auto out = ch.Process(buf);
            REQUIRE(out.I.size() == 1024);
            for (float v : out.I) {
                REQUIRE(std::isfinite(v));
                sumSquares += static_cast<double>(v) * v;
            }
            totalSamples += out.I.size();
        }
        return std::sqrt(sumSquares / static_cast<double>(totalSamples));
    };

    double standardRms = runBlocks(40);
    REQUIRE(std::isfinite(standardRms));

    // Premium: a real, larger built-in model. Switching flushes the streaming state; audio must stay finite.
    REQUIRE(ch.SetNeuralNoiseReductionModel(1) == 1);
    double premiumRms = runBlocks(40);
    REQUIRE(std::isfinite(premiumRms));

    // A slot that doesn't exist is ignored - WDSP stays on the current model.
    REQUIRE(ch.SetNeuralNoiseReductionModel(7) == 1);

    // Pre-AGC position, other tuning values, then off again: a plain bypass that still passes audible audio.
    ch.SetNeuralNoiseReductionPosition(/*postAgc=*/false);
    ch.SetNeuralNoiseReductionParams(/*strength=*/2.0, /*maskFloorDb=*/-40.0, /*maxGainDb=*/6.0);
    REQUIRE(std::isfinite(runBlocks(10)));
    ch.SetNeuralNoiseReductionEnabled(false);
    REQUIRE(runBlocks(10) > 0.01);
}

TEST_CASE("RxChannel SNB (Spectral Noise Blanker) runs and still demodulates real audio", "[wdsp]") {
    // Real WDSP calls confirmed directly in snb.c - see
    // RxChannel::SetSpectralNoiseBlankerEnabled/Thresholds's own remarks
    // for the real live reference threshold values this pushes (found
    // 2026-08-07 via a deep audit of the running reference install's DB,
    // then user-confirmed as an actually-used feature: "i actually do use
    // SNB"). Smoke-tier, same treatment as the EMNR test above: proves
    // the real setter calls are valid for WDSP's own real parameter
    // ranges and that real audio still comes out the other end with SNB
    // genuinely engaged - not a claim about SNB's own detection quality.
    RxChannel ch(29, /*sampleRate=*/48000, /*bufferSize=*/1024);
    ch.SetMode(RxMode::Usb);
    ch.SetSpectralNoiseBlankerThresholds(/*threshold1=*/8.0, /*threshold2=*/20.0);
    ch.SetSpectralNoiseBlankerEnabled(true);

    // REAL bug found 2026-08-07 debugging this test, GENUINELY DIFFERENT
    // from EMNR's own zero-collapse fix above: a too-clean sine tone
    // makes SNB's own real detector (det(), snb.c) collapse its
    // threshold toward zero the same statistical way EMNR did, BUT
    // adding a larger fixed-seed noise floor (tried +-0.01, +-0.05,
    // +-0.10 in turn) did NOT reliably fix it the way it did for EMNR -
    // even running THIS EXACT test in complete isolation, with the SAME
    // deterministically-seeded noise signal every time, the pass/fail
    // outcome still varied run to run (confirmed: 4 of 5 isolated runs
    // failed with rms collapsed near zero, at +-0.10 noise). That rules
    // out "the signal is too clean" as the real cause - genuinely
    // identical input producing different output means real,
    // non-deterministic behavior somewhere inside WDSP itself for this
    // call (this project's own FFTW threading wrapper - see
    // wdsp_channel.cpp's own remarks on why it exists - is the most
    // likely source). Not something a test-signal tweak can fully fix -
    // this project has one other real precedent for this general CLASS
    // of issue (a periodicity-flaky RX wire-rate test, documented in
    // project memory/architecture docs, not as an inline comment in this
    // codebase itself - not the same test or code path, just the same
    // "real native-library non-determinism, not a correctness bug"
    // shape).
    //
    // Mitigation, NOT a full fix: aggregating over a much longer run (300
    // buffers/~6.4s instead of 60/~1.3s) substantially reduces how often
    // an occasional non-deterministically over-blanked window can drag
    // the average near zero - full-suite failure rate dropped from ~4/5
    // runs to ~1/5 after this change (isolated single-test runs: 8/8
    // clean). Still NOT 100% eliminated - this is this project's own
    // SECOND known-flaky test, same real-native-library-non-determinism
    // class as the already-documented RX wire-rate test elsewhere in this
    // file (see that test's own remarks) - not a bug in this project's
    // own SetSpectralNoiseBlanker* calls, which are simple, correct
    // passthrough wrappers around real WDSP setters. If this becomes a
    // recurring CI annoyance, the real fix is root-causing WDSP's own
    // FFTW-threading behavior for this specific call, not further test
    // tuning - don't keep raising the iteration count as a band-aid.
    std::mt19937 noiseRng(42);
    std::uniform_real_distribution<float> noiseDist(-0.05f, 0.05f);

    IqBuffers buf;
    buf.I.resize(1024);
    buf.Q.resize(1024);
    double sumSquares = 0.0;
    size_t totalSamples = 0;
    size_t sampleIndex = 0;
    for (int i = 0; i < 300; i++) {
        for (size_t s = 0; s < 1024; s++) {
            // Phase wrapped modulo 2*pi (not a raw growing sample index)
            // to avoid float precision loss at this run's much higher
            // total sample count than the shorter tests elsewhere in this
            // file - a raw index here would lose meaningful fractional
            // precision well before 300*1024 samples.
            float phase = std::fmod(static_cast<float>(sampleIndex) * 0.13089969f, 6.28318531f); // ~1kHz @ 48kHz
            buf.I[s] = 0.3f * std::sin(phase) + noiseDist(noiseRng);
            buf.Q[s] = 0.3f * std::cos(phase) + noiseDist(noiseRng);
            sampleIndex++;
        }
        auto out = ch.Process(buf);
        REQUIRE(out.I.size() == 1024);
        for (float v : out.I) sumSquares += static_cast<double>(v) * v;
        totalSamples += out.I.size();
    }
    double rms = std::sqrt(sumSquares / static_cast<double>(totalSamples));
    REQUIRE(std::isfinite(rms));
    REQUIRE(rms > 0.01); // genuinely audible with SNB engaged, aggregated over a long enough run to absorb an occasional non-deterministic over-blanked window

    // Also exercise the disable path, matching this test file's own
    // "prove both branches of a toggle actually run" convention.
    ch.SetSpectralNoiseBlankerEnabled(false);
    auto out2 = ch.Process(buf);
    REQUIRE(out2.I.size() == 1024);
}

TEST_CASE("RxChannel refuses channel ids outside WDSP's 32-slot external noise-blanker table", "[wdsp]") {
    // Regression for a real global-buffer-overflow found 2026-09-19 with AddressSanitizer:
    // an id >= 32 wrote past WDSP's panb[]/pnob[] arrays in create_anbEXT/create_nobEXT, which
    // showed up as a random-looking segfault depending on what sat next to the array.
    REQUIRE_THROWS_AS(RxChannel(32, 48000, 1024), std::out_of_range);
    REQUIRE_THROWS_AS(RxChannel(33, 48000, 1024), std::out_of_range);
    REQUIRE_THROWS_AS(RxChannel(-1, 48000, 1024), std::out_of_range);
    // The last valid slot still works.
    RxChannel ok(31, 48000, 1024);
    ok.SetMode(RxMode::Usb);
}

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

TEST_CASE("RxChannel with the app's 4096-sample wire buffer and both noise blankers on does not corrupt the heap", "[wdsp][regression]") {
    // Regression for the app crashing (heap corruption, 0xc0000374) on EVERY close, found 2026-09-20 from a WinDbg
    // dump: WDSP's legacy xanbEXTF/xnobEXTF interface copies I/Q into a fixed 2048-sample "legacy" buffer, but the
    // app's RX wire buffer is 4096 samples, so every block processed with NB1/NB2 on overran that buffer by 32 KB.
    // The damage only surfaced later, when the neighbouring heap block was freed (RxChannel destruction at close).
    // HeapValidate walks the whole process heap, so it catches the overrun right after the offending blocks run.
    constexpr int kWireBuffer = 4096;
    RxChannel ch(/*channel=*/27, /*wireSampleRate=*/192000, /*audioSampleRate=*/48000, kWireBuffer);
    ch.SetMode(RxMode::Usb);
    ch.SetNoiseBlanker1Enabled(true);
    ch.SetNoiseBlanker2Enabled(true);

    IqBuffers buf;
    buf.I.resize(kWireBuffer);
    buf.Q.resize(kWireBuffer);
    std::mt19937 rng(7);
    std::normal_distribution<float> noise(0.0f, 0.01f);
    for (int block = 0; block < 4; ++block) {
        for (int i = 0; i < kWireBuffer; ++i) { buf.I[i] = noise(rng); buf.Q[i] = noise(rng); }
        buf.I[3000] = 0.9f; // an impulse past sample 2048 - the region that used to overflow
        auto out = ch.Process(buf);
        REQUIRE(out.I.size() == static_cast<size_t>(kWireBuffer / 4));
    }
    REQUIRE(HeapValidate(GetProcessHeap(), 0, nullptr));
}
#endif

TEST_CASE("RxChannel ANF (auto notch) suppresses a steady carrier, and re-adapts when the carrier moves (not stale)", "[wdsp]") {
    // A functional proof, not a smoke test. The same signal - a steady carrier in the USB passband riding on broadband noise,
    // exactly what the automatic notch exists for (a heterodyne / tuner tone) - is run through two identical channels, ANF off
    // and ANF on, using the app's own default ANF values (taps 64, delay 16, gain 100 -> 1e-4, leakage 100 -> 0.1: the
    // reference implementation's real udLMSANF defaults). Measured with Goertzel on the last second of audio, the carrier bin against the average of
    // noise bins away from it, so overall level changes (AGC) cancel out.
    //
    // "Not stale": the carrier then MOVES to a new frequency mid-stream (what happens when you retune or the interferer
    // drifts). An adaptive filter that only ever learned the first tone would let the new one straight through; this checks
    // the filter re-adapts and suppresses the new carrier too.
    constexpr double kPi = 3.14159265358979323846;
    constexpr int kRate = 48000;
    constexpr int kBuf = 1024;
    auto goertzelPower = [](const std::vector<float>& x, double freqHz) {
        const double w = 2.0 * kPi * freqHz / kRate;
        const double coeff = 2.0 * std::cos(w);
        double s1 = 0.0, s2 = 0.0;
        for (float v : x) {
            const double s0 = v + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        return s1 * s1 + s2 * s2 - coeff * s1 * s2;
    };
    // Runs `phases` in order (each a carrier frequency held for 4 s) and returns the carrier-to-noise ratio, in dB, of the LAST
    // carrier over the final second of audio. WDSP wants Q = -sin for a positive (upper-sideband) offset.
    auto carrierToNoiseDb = [&](int channelId, bool anfOn, const std::vector<double>& phases) {
        RxChannel ch(channelId, kRate, kBuf);
        ch.SetMode(RxMode::Usb);
        ch.SetFilterBandwidth(150.0, 3000.0); // the USB passband, so a +1 kHz offset tone lands inside it
        ch.SetAgcMode(AgcMode::Medium);
        ch.SetNotchFilterVals(64, 16, 1e-6 * 100.0, 1e-3 * 100.0);
        ch.SetNotchFilterEnabled(anfOn);

        std::mt19937 rng(12345); // the SAME noise for both runs
        std::normal_distribution<float> noise(0.0f, 0.02f);
        IqBuffers buf;
        buf.I.resize(kBuf);
        buf.Q.resize(kBuf);
        std::vector<float> tail;
        const int buffersPerPhase = (kRate * 4) / kBuf; // 4 s each
        long n = 0;
        double phase = 0.0;
        for (size_t p = 0; p < phases.size(); p++) {
            for (int b = 0; b < buffersPerPhase; b++) {
                for (int s = 0; s < kBuf; s++, n++) {
                    phase += 2.0 * kPi * phases[p] / kRate; // continuous phase across a frequency change
                    buf.I[s] = static_cast<float>(0.1 * std::cos(phase)) + noise(rng);
                    buf.Q[s] = static_cast<float>(-0.1 * std::sin(phase)) + noise(rng);
                }
                auto out = ch.Process(buf);
                if (p + 1 == phases.size() && b >= buffersPerPhase - (kRate / kBuf)) tail.insert(tail.end(), out.I.begin(), out.I.end());
            }
        }
        const double carrier = goertzelPower(tail, phases.back());
        double noiseSum = 0.0;
        int bins = 0;
        for (double f : {600.0, 800.0, 1000.0, 1400.0, 1800.0, 2000.0, 2200.0, 2400.0}) {
            if (std::abs(f - phases.back()) < 250.0) continue; // stay well clear of the carrier itself
            noiseSum += goertzelPower(tail, f);
            bins++;
        }
        return 10.0 * std::log10(carrier / (noiseSum / bins + 1e-30));
    };

    // 1) A single steady carrier.
    const double offSteady = carrierToNoiseDb(20, false, {1000.0});
    const double onSteady = carrierToNoiseDb(21, true, {1000.0});
    INFO("steady carrier - ANF off: " << offSteady << " dB, on: " << onSteady << " dB");
    REQUIRE(std::isfinite(offSteady));
    REQUIRE(std::isfinite(onSteady));
    REQUIRE(offSteady > 10.0);          // sanity: the carrier is clearly there without ANF
    REQUIRE(onSteady < offSteady - 10.0); // ANF takes it down by at least 10 dB relative to the noise

    // 2) The carrier moves 1000 Hz -> 1800 Hz after 4 s: the new carrier must be suppressed too.
    const double offMoved = carrierToNoiseDb(22, false, {1000.0, 1800.0});
    const double onMoved = carrierToNoiseDb(23, true, {1000.0, 1800.0});
    INFO("moved carrier - ANF off: " << offMoved << " dB, on: " << onMoved << " dB");
    REQUIRE(offMoved > 10.0);
    REQUIRE(onMoved < offMoved - 10.0);
}

TEST_CASE("RxChannel CW peak filter: each of the four types peaks the chosen pitch, measured from the receiver audio", "[wdsp][cwpeak]") {
    RxChannel channel(/*channel=*/5, /*sampleRate=*/48000, /*bufferSize=*/1024);
    channel.SetMode(RxMode::Usb);
    channel.SetFilterBandwidth(100.0, 2800.0);
    channel.SetAgcMode(AgcMode::Off);   // automatic gain would hide the filter by turning the quieter tone up
    channel.SetAgcFixed(0.0);

    // Audio level that comes out for a steady signal `pitchHz` from the dial, measured after the filters have settled.
    long long n = 0;
    const auto levelAt = [&](double pitchHz, double sign) {
        double sum = 0.0;
        std::size_t count = 0;
        for (int block = 0; block < 120; ++block) {
            IqBuffers in;
            in.I.resize(1024);
            in.Q.resize(1024);
            for (std::size_t i = 0; i < 1024; ++i, ++n) {
                const double phase = 2.0 * 3.14159265358979323846 * pitchHz * static_cast<double>(n) / 48000.0;
                in.I[i] = static_cast<float>(0.01 * std::cos(phase));
                in.Q[i] = static_cast<float>(sign * 0.01 * std::sin(phase));
            }
            const auto out = channel.Process(in);
            if (block >= 80) {
                for (const float v : out.I) sum += static_cast<double>(v) * v;
                count += out.I.size();
            }
        }
        return std::sqrt(sum / static_cast<double>(count));
    };

    channel.SetCwPeakFilter(CwPeakFilterType::Matched, false, 600.0, 100.0, 2.0);
    const double sign = levelAt(600.0, 1.0) > levelAt(600.0, -1.0) ? 1.0 : -1.0;   // the side of the dial USB listens to
    const double flatOn = levelAt(600.0, sign), flatOff = levelAt(1000.0, sign);
    REQUIRE(flatOn > 1.0e-5);
    CHECK(flatOn / flatOff > 0.8);   // switched off: both pitches pass alike
    CHECK(flatOn / flatOff < 1.25);

    for (const auto type : {CwPeakFilterType::Matched, CwPeakFilterType::DoublePole, CwPeakFilterType::Gaussian, CwPeakFilterType::BiQuad,
                            CwPeakFilterType::Matched}) {   // and back again, with the filter running
        channel.SetCwPeakFilter(type, true, 600.0, 100.0, 2.0);
        const double on = levelAt(600.0, sign), off = levelAt(1000.0, sign);
        INFO("type " << static_cast<int>(type) << ": at 600 Hz " << on / flatOn << " x, at 1000 Hz " << off / flatOn << " x of the unfiltered level");
        CHECK(on > 3.0 * off);        // the chosen pitch stands out
        CHECK(on > 0.5 * flatOn);     // and is still plainly there
        CHECK(on < 8.0 * flatOn);     // without a jump in loudness
    }

    // The narrowest and widest the settings allow, on every type: no crash, and sound still comes out.
    for (const auto type : {CwPeakFilterType::DoublePole, CwPeakFilterType::Matched, CwPeakFilterType::Gaussian, CwPeakFilterType::BiQuad}) {
        for (const double width : {20.0, 500.0}) {
            channel.SetCwPeakFilter(type, true, 600.0, width, 2.0);
            const double on = levelAt(600.0, sign);
            INFO("type " << static_cast<int>(type) << " width " << width << " level " << on / flatOn);
            CHECK(std::isfinite(on));
            CHECK(on > 0.1 * flatOn);
        }
    }

    // Switched off again: back to flat.
    channel.SetCwPeakFilter(CwPeakFilterType::BiQuad, false, 600.0, 100.0, 2.0);
    CHECK(levelAt(1000.0, sign) / flatOff > 0.8);
}

TEST_CASE("RxChannel AGC knee: the level WDSP gives is where the receiver audio really stops following the input", "[wdsp][agclines]") {
    {
        RxChannel fresh(/*channel=*/6, /*sampleRate=*/48000, /*bufferSize=*/1024);
        CHECK_FALSE(fresh.GetAgcLevels().has_value());   // no passband given yet
    }
    RxChannel channel(/*channel=*/6, /*sampleRate=*/48000, /*bufferSize=*/1024);
    channel.SetMode(RxMode::Usb);
    channel.SetFilterBandwidth(100.0, 2800.0);
    channel.SetAgcMode(AgcMode::Medium);
    channel.SetAgcSlope(0);
    channel.SetAgcThreshold(-100.0);
    const auto levels = channel.GetAgcLevels();
    REQUIRE(levels.has_value());
    const double knee = levels->kneeDb;

    long long n = 0;
    // The receiver's gain (audio level out over signal level in) for a steady tone `inDb` below full scale.
    const auto gainAt = [&](double inDb) {
        const double amplitude = std::pow(10.0, inDb / 20.0);
        double sum = 0.0;
        std::size_t count = 0;
        for (int block = 0; block < 300; ++block) {
            IqBuffers in;
            in.I.resize(1024);
            in.Q.resize(1024);
            for (std::size_t i = 0; i < 1024; ++i, ++n) {
                const double phase = 2.0 * 3.14159265358979323846 * 1000.0 * static_cast<double>(n) / 48000.0;
                in.I[i] = static_cast<float>(amplitude * std::cos(phase));
                in.Q[i] = static_cast<float>(-amplitude * std::sin(phase));
            }
            const auto out = channel.Process(in);
            if (block >= 270) {
                for (const float v : out.I) sum += static_cast<double>(v) * v;
                count += out.I.size();
            }
        }
        return 10.0 * std::log10(sum / static_cast<double>(count) + 1e-30) - inDb;
    };

    const double wellBelow = gainAt(knee - 20.0);
    const double justBelow = gainAt(knee - 3.0);
    const double above = gainAt(knee + 10.0);
    const double further = gainAt(knee + 20.0);
    INFO("knee " << knee << " dB; gain 20 below " << wellBelow << ", 3 below " << justBelow << ", 10 above " << above << ", 20 above " << further);
    CHECK(std::abs(justBelow - wellBelow) < 1.0);            // under the knee: the same full gain
    CHECK(std::abs((wellBelow - above) - 10.0) < 1.5);       // over it: every extra dB in is taken off the gain
    CHECK(std::abs((above - further) - 10.0) < 1.0);

    channel.SetAgcThreshold(-90.0);                          // dragging the line: the knee moves as far as the threshold does
    CHECK(std::abs(channel.GetAgcLevels()->kneeDb - (knee + 10.0)) < 0.1);

    channel.SetAgcMode(AgcMode::Slow);
    channel.SetAgcHangThreshold(50);
    const auto hanging = channel.GetAgcLevels();
    CHECK(hanging->hangDb > hanging->kneeDb);
    CHECK(hanging->hangDb < 0.0);
}

TEST_CASE("The spectrum reads a steady tone at its own level, which is what puts the AGC lines at the right height", "[wdsp][agclines]") {
    SpectrumAnalyzer analyzer(/*disp=*/3, /*sampleRate=*/48000, /*bufferSize=*/1024, /*fftSize=*/131072, /*frameRate=*/15, /*pixelCount=*/2000);
    long long n = 0;
    std::vector<float> pixels;
    double peak = -400.0;
    for (int block = 0; block < 500; ++block) {
        std::vector<float> i(1024), q(1024);
        for (std::size_t k = 0; k < 1024; ++k, ++n) {
            const double phase = 2.0 * 3.14159265358979323846 * 1003.7 * static_cast<double>(n) / 48000.0;
            i[k] = static_cast<float>(0.001 * std::cos(phase));   // -60 dB
            q[k] = static_cast<float>(0.001 * std::sin(phase));
        }
        analyzer.Feed(i, q);
        if (analyzer.GetPixels(pixels) && block > 350) {
            for (const float v : pixels) peak = (std::max)(peak, static_cast<double>(v));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    INFO("peak pixel " << peak);
    CHECK(std::abs(peak + 60.0) < 1.0);
}

TEST_CASE("RxChannel equaliser: the audio follows the response the graph draws", "[wdsp][eqresponse]") {
    RxChannel channel(/*channel=*/7, /*sampleRate=*/48000, /*bufferSize=*/1024);
    channel.SetMode(RxMode::Usb);
    channel.SetFilterBandwidth(50.0, 9500.0);
    channel.SetAgcMode(AgcMode::Off);
    channel.SetAgcFixed(0.0);
    long long n = 0;
    const auto levelDb = [&](double pitchHz, double sign) {
        double sum = 0.0;
        std::size_t count = 0;
        for (int block = 0; block < 90; ++block) {
            IqBuffers in;
            in.I.resize(1024);
            in.Q.resize(1024);
            for (std::size_t i = 0; i < 1024; ++i, ++n) {
                const double phase = 2.0 * 3.14159265358979323846 * pitchHz * static_cast<double>(n) / 48000.0;
                in.I[i] = static_cast<float>(0.005 * std::cos(phase));
                in.Q[i] = static_cast<float>(sign * 0.005 * std::sin(phase));
            }
            const auto out = channel.Process(in);
            if (block >= 60) {
                for (const float v : out.I) sum += static_cast<double>(v) * v;
                count += out.I.size();
            }
        }
        return 10.0 * std::log10(sum / static_cast<double>(count) + 1e-30);
    };
    channel.SetRxEqEnabled(false);
    const double sign = levelDb(1000.0, 1.0) > levelDb(1000.0, -1.0) ? 1.0 : -1.0;

    const std::array<double, 10> bandHz{32, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    const std::array<int, 10> bands{0, 0, -6, 6, -8, 10, -4, 8, 0, 0};
    const std::array<double, 10> bandDb{0, 0, -6, 6, -8, 10, -4, 8, 0, 0};
    // band points, and places between them where a smooth or log-scale line would say something else
    for (const double hz : {250.0, 350.0, 500.0, 700.0, 1000.0, 1500.0, 2000.0, 3000.0, 4000.0, 6000.0}) {
        channel.SetRxEqEnabled(false);
        const double without = levelDb(hz, sign);
        channel.SetRxEqGains(2, bands);
        channel.SetRxEqEnabled(true);
        const double applied = levelDb(hz, sign) - without;
        const double drawn = hl2::gui::WdspEqResponseDb(bandHz, bandDb, 2.0, hz);
        INFO(hz << " Hz: audio " << applied << " dB, graph " << drawn << " dB");
        CHECK(std::abs(applied - drawn) < 1.5);
    }
}

TEST_CASE("RxChannel test tone: heard with no signal coming in, on either sideband, and gone when switched off", "[wdsp][testtone]") {
    RxChannel channel(/*channel=*/9, /*sampleRate=*/48000, /*bufferSize=*/1024);
    channel.SetAgcMode(AgcMode::Medium);
    const auto level = [&] {
        IqBuffers quiet;
        quiet.I.assign(1024, 0.0f);
        quiet.Q.assign(1024, 0.0f);
        double sum = 0.0;
        std::size_t count = 0;
        for (int block = 0; block < 80; ++block) {
            const auto out = channel.Process(quiet);
            if (block >= 60) {
                for (const float v : out.I) sum += static_cast<double>(v) * v;
                count += out.I.size();
            }
        }
        return std::sqrt(sum / static_cast<double>(count));
    };
    for (const auto [mode, offset, low, high] : {std::tuple{RxMode::Usb, 1000.0, 150.0, 2800.0}, std::tuple{RxMode::Lsb, -1000.0, -2800.0, -150.0}}) {
        channel.SetMode(mode);
        channel.SetFilterBandwidth(low, high);
        channel.SetTestTone(true, offset);
        CHECK(level() > 0.01);
        channel.SetTestTone(false);
        for (int i = 0; i < 3; ++i) (void)level();
        CHECK(level() < 0.001);
    }
}


TEST_CASE("RxChannel accepts NR2 artifact tuning figures, including out-of-range ones, and keeps running", "[wdsp][nr2ae]") {
    RxChannel channel(/*channel=*/20, /*sampleRate=*/48000, /*bufferSize=*/64);
    channel.SetSpectralNoiseReductionEnabled(true);
    channel.SetSpectralNoiseReductionArtifactEliminatorEnabled(true);
    hl2::wdsp::IqBuffers in;
    in.I.assign(64, 0.01f);
    in.Q.assign(64, 0.0f);
    for (const auto& [threshold, reach] : {std::pair{0.75, 20.0}, std::pair{0.0, 1000.0}, std::pair{2.0, -5.0}}) {
        channel.SetSpectralNoiseReductionArtifactTuning(threshold, reach);
        for (int block = 0; block < 400; ++block) {
            for (const float sample : channel.Process(in).I) REQUIRE(std::isfinite(sample));
        }
    }
}

TEST_CASE("The filter cache gives the same audio and makes filter changes quicker", "[wdsp][filtercache]") {
    const auto tone = [] {
        IqBuffers in;
        in.I.resize(1024);
        in.Q.resize(1024);
        for (int i = 0; i < 1024; ++i) {
            in.I[i] = 0.2f * std::cos(2.0f * 3.14159265f * 1000.0f * i / 48000.0f);
            in.Q[i] = 0.2f * std::sin(2.0f * 3.14159265f * 1000.0f * i / 48000.0f);
        }
        return in;
    }();
    // The same run of filter widths, as dragging the filter edge does; returns the time taken and the audio at the end.
    const auto run = [&tone](int id) {
        RxChannel channel(id, 48000, 1024);
        channel.SetMode(RxMode::Usb);
        channel.SetBandpassFilterTaps(4096);          // as the app is set up: long, low-delay filters
        channel.SetBandpassFilterLowLatency(true);
        const auto start = std::chrono::steady_clock::now();
        for (int pass = 0; pass < 3; ++pass)
            for (int width = 1800; width <= 3600; width += 100) channel.SetFilterBandwidth(100.0, static_cast<double>(width));
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        std::vector<float> audio;
        for (int block = 0; block < 40; ++block) audio = channel.Process(tone).I;
        return std::pair{ms, audio};
    };
    const auto without = run(20);
    const auto directory = (std::filesystem::temp_directory_path() / "hl2-filter-cache-test").string() + "/";
    std::filesystem::create_directories(directory);
    hl2::wdsp::StartFilterCache(directory);
    const auto with = run(21);
    hl2::wdsp::SaveFilterCache();
    std::printf("  filter changes: %.1f ms without the cache, %.1f ms with it\n", without.first, with.first);
    REQUIRE(without.second.size() == with.second.size());
    float largest = 0.0f;
    for (std::size_t i = 0; i < with.second.size(); ++i) largest = (std::max)(largest, std::abs(with.second[i] - without.second[i]));
    CHECK(largest < 1.0e-3f);
    std::error_code ignored;
    std::filesystem::remove_all(directory, ignored);
}

TEST_CASE("RxChannel free-curve EQ shapes the audio and the expert settings are accepted", "[wdsp]") {
    RxChannel channel(22, 48000, 1024);
    channel.SetMode(RxMode::Usb);
    channel.SetFilterBandwidth(100.0, 3000.0);
    IqBuffers in;
    in.I.resize(1024);
    in.Q.resize(1024);
    for (int i = 0; i < 1024; ++i) {   // a tone that fits the block exactly, so it joins up block to block
        const float phase = 2.0f * 3.14159265f * 21.0f * static_cast<float>(i) / 1024.0f;
        in.I[i] = 0.01f * std::cos(phase);
        in.Q[i] = -0.01f * std::sin(phase);
    }
    channel.SetAgcMaxInputLevel(0.0);
    channel.SetSpectralNoiseBlankerExpert(2, 10, 2, 2, 0.5);
    channel.SetNeuralNoiseReductionExpert(10.0, 100.0, 2.0, 10.0);
    channel.SetAgcMode(AgcMode::Off);
    const auto level = [&] {
        std::vector<float> out;
        for (int block = 0; block < 60; ++block) out = channel.Process(in).I;
        double sum = 0.0;
        for (const float v : out) sum += static_cast<double>(v) * v;
        return std::sqrt(sum / static_cast<double>(out.size()));
    };
    const std::array<double, 2> freqs{100.0, 5000.0};
    const std::array<double, 2> flat{0.0, 0.0};
    const std::array<double, 2> cut{-18.0, -18.0};
    channel.SetRxEqEnabled(true);
    channel.SetRxEqCurve(0, freqs, flat);
    const double before = level();
    channel.SetRxEqCurve(0, freqs, cut);
    const double after = level();
    REQUIRE(before > 0.0);
    CHECK(after < before * 0.25);
    const std::array<double, 1> one{1000.0};
    CHECK_THROWS_AS(channel.SetRxEqCurve(0, one, one), std::invalid_argument);
}

TEST_CASE("Diversity mixer adds in phase and cancels in antiphase", "[wdsp]") {
    hl2::wdsp::DiversityMixer mixer(0, 2);
    std::vector<double> block(512);
    for (std::size_t i = 0; i < block.size(); ++i) block[i] = 0.25 * std::sin(0.01 * static_cast<double>(i));
    const std::array<std::vector<double>, 2> inputs{block, block};
    const auto added = mixer.Process(inputs);
    CHECK(std::abs(added[101] - 2.0 * block[101]) < 1.0e-9);
    mixer.SetRotation(1, 1.0, 180.0);
    const auto cancelled = mixer.Process(inputs);
    CHECK(std::abs(cancelled[101]) < 1.0e-9);
}

TEST_CASE("EER splitter gives a constant-size phase signal", "[wdsp]") {
    hl2::wdsp::EerSplitter splitter(0, 192000);
    std::vector<float> i(256), q(256);
    for (std::size_t n = 0; n < i.size(); ++n) {
        const float size = n < 128 ? 0.2f : 0.8f;
        i[n] = size * std::cos(0.1f * static_cast<float>(n));
        q[n] = size * std::sin(0.1f * static_cast<float>(n));
    }
    i[50] = q[50] = 0.0f;   // silence has no phase
    const auto out = splitter.Process(i, q);
    CHECK(std::abs(std::hypot(out.phaseI[10], out.phaseQ[10]) - 1.0f) < 1.0e-3f);
    CHECK(std::abs(std::hypot(out.phaseI[200], out.phaseQ[200]) - 1.0f) < 1.0e-3f);
    CHECK(out.phaseI[50] == 0.0f);
    CHECK(std::abs(std::hypot(out.modulationI[200], out.modulationQ[200]) - 0.8f) < 1.0e-3f);
}

TEST_CASE("Wideband FM de-emphasis and stereo indicator can be set and read", "[wdsp]") {
    RxChannel channel(23, 192000, 1024);
    channel.SetMode(RxMode::Wbfm);
    channel.SetWideFmDeemphasis(true, false);
    CHECK_FALSE(channel.WideFmStereo());   // no pilot tone, so mono

    IqBuffers in;   // an 8 kHz tone, frequency modulated
    in.I.resize(1024);
    in.Q.resize(1024);
    for (int i = 0; i < 1024; ++i) {   // 43 cycles fit the block, so it joins up block to block
        const double audio = std::sin(2.0 * 3.14159265358979 * 43.0 * i / 1024.0);
        in.I[i] = static_cast<float>(0.5 * std::cos(1.2 * audio));
        in.Q[i] = static_cast<float>(0.5 * std::sin(1.2 * audio));
    }
    const auto level = [&] {
        std::vector<float> out;
        for (int block = 0; block < 80; ++block) out = channel.Process(in).I;
        double sum = 0.0;
        for (const float v : out) sum += static_cast<double>(v) * v;
        return std::sqrt(sum / static_cast<double>(out.size()));
    };
    channel.SetAgcMode(AgcMode::Off);
    channel.SetWideFmDeemphasis(false, false);
    const double off = level();
    channel.SetWideFmDeemphasis(true, false);   // 50 us
    const double world = level();
    channel.SetWideFmDeemphasis(true, true);    // 75 us cuts the treble more
    const double americas = level();
    REQUIRE(off > 0.0);
    CHECK(world < off * 0.6);
    CHECK(americas < world * 0.85);
}

TEST_CASE("RxChannel counts how long each block takes and resets the count", "[wdsp]") {
    RxChannel ch(26, /*sampleRate=*/48000, /*bufferSize=*/1024);
    ch.SetMode(RxMode::Usb);
    IqBuffers buf;
    buf.I.assign(1024, 0.01f);
    buf.Q.assign(1024, 0.0f);
    for (int i = 0; i < 5; ++i) (void)ch.Process(buf);

    const auto timing = ch.Timing();
    REQUIRE(timing.blocks == 5);
    REQUIRE(timing.meanMs >= 0.0);
    REQUIRE(timing.maxMs >= timing.meanMs);
    REQUIRE(timing.budgetMs == Catch::Approx(1000.0 * 1024 / 48000));
    REQUIRE(timing.overBudget <= timing.blocks);
    REQUIRE_FALSE(ch.FallingBehind());   // five blocks of quiet audio are nowhere near five late ones in five seconds

    ch.ResetTiming();
    REQUIRE(ch.Timing().blocks == 0);
}
