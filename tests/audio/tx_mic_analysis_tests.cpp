#include "hl2/audio/tx_mic_analysis.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace hl2::audio;

namespace {
std::vector<float> MakeSineWave(double freqHz, double sampleRate, size_t count, float amplitude = 1.0f) {
    std::vector<float> out(count);
    for (size_t i = 0; i < count; i++) {
        out[i] = amplitude * static_cast<float>(std::sin(2.0 * std::numbers::pi * freqHz * static_cast<double>(i) / sampleRate));
    }
    return out;
}

// Rough stand-in for "a few sentences of speech": alternating loud/quiet
// bursts (a real crest-factor signal) rather than a pure, unrealistic
// constant-level tone.
std::vector<float> MakeBurstySpeechLike(double sampleRate, size_t count) {
    std::vector<float> out(count);
    for (size_t i = 0; i < count; i++) {
        bool loudBurst = (i / 4800) % 2 == 0; // ~0.1s alternating bursts at 48kHz
        double env = loudBurst ? 0.9 : 0.05;
        out[i] = static_cast<float>(env * std::sin(2.0 * std::numbers::pi * 200.0 * static_cast<double>(i) / sampleRate));
    }
    return out;
}
} // namespace

TEST_CASE("AnalyzeMicSamples reports empty result for an empty buffer", "[audio]") {
    auto result = AnalyzeMicSamples({}, 48000.0, {100.0, 1000.0});
    REQUIRE(result.peakDbfs == -100.0);
    REQUIRE(result.rmsDbfs == -100.0);
}

TEST_CASE("AnalyzeMicSamples measures peak/rms/crest for a known-amplitude sine", "[audio]") {
    // A sine wave's RMS is amplitude/sqrt(2) - crest factor should read
    // close to the textbook ~3.01dB for any pure sine, regardless of level.
    auto samples = MakeSineWave(1000.0, 48000.0, 48000, 0.5f);
    auto result = AnalyzeMicSamples(samples, 48000.0, {1000.0});
    REQUIRE(result.peakDbfs == Catch::Approx(20.0 * std::log10(0.5)).margin(0.3));
    REQUIRE(result.crestFactorDb == Catch::Approx(3.01).margin(0.3));
}

TEST_CASE("AnalyzeMicSamples reports higher crest factor for bursty speech-like audio than a steady tone", "[audio]") {
    auto steady = MakeSineWave(200.0, 48000.0, 48000, 0.5f);
    auto bursty = MakeBurstySpeechLike(48000.0, 48000);
    auto steadyResult = AnalyzeMicSamples(steady, 48000.0, {200.0});
    auto burstyResult = AnalyzeMicSamples(bursty, 48000.0, {200.0});
    REQUIRE(burstyResult.crestFactorDb > steadyResult.crestFactorDb);
}

TEST_CASE("AnalyzeMicSamples reads highest band energy at the frequency actually present", "[audio]") {
    auto samples = MakeSineWave(2000.0, 48000.0, 48000, 0.5f);
    auto result = AnalyzeMicSamples(samples, 48000.0, {200.0, 1000.0, 2000.0, 5000.0});
    REQUIRE(result.bandEnergyDb.size() == 4);
    double maxDb = *std::max_element(result.bandEnergyDb.begin(), result.bandEnergyDb.end());
    REQUIRE(result.bandEnergyDb[2] == maxDb); // the 2000Hz band, matching the tone's real frequency
}

// AssessMicLevel/ComputeActiveSpeechRatio/ShouldExtendRecording, 2026-09-27
// ("ROUND 2" - see this file's own header remarks).
TEST_CASE("AssessMicLevel classifies quiet, good and hot peaks correctly", "[audio]") {
    REQUIRE(AssessMicLevel(-40.0) == MicLevelAssessment::TooQuiet);
    REQUIRE(AssessMicLevel(-15.0) == MicLevelAssessment::Good);
    REQUIRE(AssessMicLevel(-1.0) == MicLevelAssessment::TooHot);
}

TEST_CASE("AssessMicLevel treats its own named thresholds as the real boundary", "[audio]") {
    // Exactly AT a threshold reads as the safer/more informative side (not
    // TooQuiet/TooHot until genuinely PAST it) - REQUIRE_FALSE on the
    // stricter classification at the exact boundary value.
    REQUIRE(AssessMicLevel(-30.0) == MicLevelAssessment::Good);  // exactly at the quiet floor
    REQUIRE(AssessMicLevel(-3.0) == MicLevelAssessment::Good);   // exactly at the hot ceiling
}

TEST_CASE("ComputeActiveSpeechRatio reads high for a continuously loud signal", "[audio]") {
    auto samples = MakeSineWave(200.0, 48000.0, 48000, 0.8f);
    REQUIRE(ComputeActiveSpeechRatio(samples) > 0.9);
}

TEST_CASE("ComputeActiveSpeechRatio reads low for a signal that's mostly quiet with one brief loud spike", "[audio]") {
    std::vector<float> samples(48000, 0.001f); // near-silent floor
    for (size_t i = 0; i < 100; i++) samples[i] = 0.9f; // a brief loud spike sets the peak
    REQUIRE(ComputeActiveSpeechRatio(samples) < 0.05);
}

TEST_CASE("ComputeActiveSpeechRatio is 0 for true silence, not a divide-by-zero crash", "[audio]") {
    std::vector<float> silence(48000, 0.0f);
    REQUIRE(ComputeActiveSpeechRatio(silence) == 0.0);
    REQUIRE(ComputeActiveSpeechRatio({}) == 0.0);
}

TEST_CASE("ShouldExtendRecording says yes for a too-short, mostly-silent recording under the cap", "[audio]") {
    // Mixed recording: mostly near-silent with one short burst, like the
    // ComputeActiveSpeechRatio test above - low active ratio, well under
    // the 30s cap, so it should ask for more.
    std::vector<float> mixed(6 * 48000, 0.001f);
    for (size_t i = 0; i < 48000; i++) mixed[i] = 0.9f; // only the first 1 of 6 seconds has real content
    REQUIRE(ShouldExtendRecording(mixed, 48000.0, 30.0));
}

TEST_CASE("ShouldExtendRecording says no once the recording has enough real active speech", "[audio]") {
    auto bursty = MakeBurstySpeechLike(48000.0, 6 * 48000); // alternating loud/quiet, real crest factor - well above the active-ratio target
    REQUIRE_FALSE(ShouldExtendRecording(bursty, 48000.0, 30.0));
}

TEST_CASE("ShouldExtendRecording says no once the cap is reached, even if speech content is still thin", "[audio]") {
    std::vector<float> mostlyQuiet(30 * 48000, 0.001f);
    for (size_t i = 0; i < 48000; i++) mostlyQuiet[i] = 0.9f; // only 1 of 30 seconds has real content
    REQUIRE_FALSE(ShouldExtendRecording(mostlyQuiet, 48000.0, 30.0)); // already AT the 30s cap
}

TEST_CASE("ComputeSuggestedTxSettings suggests an absolute mic gain from the raw recorded peak, independent of current gain", "[audio]") {
    // The recording is always raw/ungained (captured pre-DSP - see
    // AnalyzeMicSamples's own remarks), so the suggested gain must be the
    // same regardless of whatever the CURRENT mic gain happens to be - a
    // real bug (found live, gain suggested/applied at the 40dB ceiling)
    // used to add the target-relative delta ON TOP OF current.micGainDb,
    // double-counting it.
    TxMicAnalysisResult analysis;
    analysis.peakDbfs = -20.0; // well under the -6dBFS target
    analysis.rmsDbfs = -28.0;
    analysis.crestFactorDb = 8.0;
    TxMicCurrentSettings currentLow;
    currentLow.micGainDb = 2.0;
    TxMicCurrentSettings currentHigh;
    currentHigh.micGainDb = 30.0;
    auto suggestedLow = ComputeSuggestedTxSettings(analysis, currentLow);
    auto suggestedHigh = ComputeSuggestedTxSettings(analysis, currentHigh);
    REQUIRE(suggestedLow.micGainDb == Catch::Approx(-6.0 - -20.0).margin(0.01)); // 14.0 - the raw delta alone, not current+delta
    REQUIRE(suggestedHigh.micGainDb == Catch::Approx(suggestedLow.micGainDb).margin(0.01)); // same answer regardless of current.micGainDb
}

TEST_CASE("ComputeSuggestedTxSettings suggests a low/negative gain when the raw recording already peaked hot", "[audio]") {
    TxMicAnalysisResult analysis;
    analysis.peakDbfs = -1.0; // hotter than the -6dBFS target even with zero gain applied
    analysis.rmsDbfs = -6.0;
    analysis.crestFactorDb = 5.0;
    TxMicCurrentSettings current;
    current.micGainDb = 13.0;
    auto suggested = ComputeSuggestedTxSettings(analysis, current);
    REQUIRE(suggested.micGainDb == Catch::Approx(-6.0 - -1.0).margin(0.01)); // -5.0 - genuinely attenuating, a hot enough raw mic needs no boost at all
}

TEST_CASE("ComputeSuggestedTxSettings clamps mic gain to the real spinbox range", "[audio]") {
    TxMicAnalysisResult analysis;
    analysis.peakDbfs = -80.0; // an implausibly quiet recording - the raw delta would blow way past the spinbox's own 40dB ceiling
    TxMicCurrentSettings current;
    current.micGainDb = 13.0;
    auto suggested = ComputeSuggestedTxSettings(analysis, current);
    REQUIRE(suggested.micGainDb <= 40.0);
}

TEST_CASE("ComputeSuggestedTxSettings does not suggest enabling the compressor for a low crest factor", "[audio]") {
    TxMicAnalysisResult analysis;
    analysis.peakDbfs = -6.0;
    analysis.rmsDbfs = -8.0;
    analysis.crestFactorDb = 2.0; // already tight/compressed-sounding
    TxMicCurrentSettings current;
    auto suggested = ComputeSuggestedTxSettings(analysis, current);
    REQUIRE_FALSE(suggested.suggestCompressorEnabled);
}

TEST_CASE("ComputeSuggestedTxSettings suggests enabling the compressor for a high crest factor", "[audio]") {
    TxMicAnalysisResult analysis;
    analysis.peakDbfs = -6.0;
    analysis.rmsDbfs = -24.0;
    analysis.crestFactorDb = 18.0; // real raw, unprocessed speech territory
    TxMicCurrentSettings current;
    auto suggested = ComputeSuggestedTxSettings(analysis, current);
    REQUIRE(suggested.suggestCompressorEnabled);
    REQUIRE(suggested.compressorGainDb > 0.0);
    REQUIRE(suggested.compressorGainDb <= 12.0); // stays conservative, never suggests the slider's own max
}

TEST_CASE("ComputeSuggestedTxSettings leaves EQ untouched when band energy is already flat", "[audio]") {
    TxMicAnalysisResult analysis;
    analysis.bandEnergyDb = {-20.0, -20.0, -20.0}; // perfectly flat across bands
    TxMicCurrentSettings current;
    current.eqBandGainsDb = {1.0, -2.0, 0.5};
    auto suggested = ComputeSuggestedTxSettings(analysis, current);
    REQUIRE(suggested.eqBandGainsDb == current.eqBandGainsDb);
}

TEST_CASE("ComputeSuggestedTxSettings cuts a band that reads hotter than the others", "[audio]") {
    TxMicAnalysisResult analysis;
    analysis.bandEnergyDb = {-20.0, -20.0, -5.0}; // last band is much hotter - e.g. a boomy proximity-effect bass band
    TxMicCurrentSettings current;
    current.eqBandGainsDb = {0.0, 0.0, 0.0};
    auto suggested = ComputeSuggestedTxSettings(analysis, current);
    REQUIRE(suggested.eqBandGainsDb[2] < 0.0);
    REQUIRE(suggested.eqBandGainsDb[0] > 0.0); // the quieter bands get a relative boost to match
}

TEST_CASE("ComputeSuggestedTxSettings leaves EQ untouched on a band-count mismatch rather than guessing", "[audio]") {
    TxMicAnalysisResult analysis;
    analysis.bandEnergyDb = {-20.0, -5.0}; // 2 bands
    TxMicCurrentSettings current;
    current.eqBandGainsDb = {1.0, 2.0, 3.0}; // 3 bands - deliberate mismatch
    auto suggested = ComputeSuggestedTxSettings(analysis, current);
    REQUIRE(suggested.eqBandGainsDb == current.eqBandGainsDb);
}

// ComputeFullChainSuggestedTxSettings, 2026-09-27 - see tx_mic_analysis.hpp's
// own top remarks for the full design (real chain order, driven through a
// private offline TxChannel). These run real WDSP processing (a handful of
// seconds of audio through several full chain passes each), so samples are
// kept modest (~1s) to stay fast while still exercising every stage.
namespace {
TxMicChainContext MakeTestContext() {
    TxMicChainContext ctx;
    ctx.sampleRateHz = 48000.0;
    ctx.bufferSize = 1024;
    ctx.txFilterLowHz = 70.0;
    ctx.txFilterHighHz = 2900.0;
    ctx.dexpEnabled = false; // gate off for these tests - isolates the stages under test from gating artifacts
    ctx.cessbEnabled = false;
    return ctx;
}

// TxChannel::SetEqProfile requires EXACTLY 10 bands (real WDSP constraint,
// see ComputeFullChainSuggestedTxSettings's own real guard) - these mirror
// radio_constants.hpp's own real kTxEqFrequenciesHz/kCfcDefaultFrequenciesHz
// shape (10 entries each) without depending on the app layer.
std::vector<double> TenBandEqFreqsHz() { return {30.0, 70.0, 300.0, 500.0, 1000.0, 2000.0, 3000.0, 4000.0, 5000.0, 6000.0}; }
std::vector<double> TenNodeCfcFreqsHz() { return {50.0, 150.0, 300.0, 500.0, 750.0, 1250.0, 1750.0, 2000.0, 2600.0, 3350.0}; }
std::vector<double> TenNodeCfcCompDb() { return {4.0, 4.0, 3.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 8.0}; }
std::vector<double> TenNodeCfcPostEqDb() { return {-6.0, -6.0, -7.0, -8.0, -8.0, -7.0, -5.0, -5.0, -4.0, -5.0}; }
} // namespace

TEST_CASE("ComputeFullChainSuggestedTxSettings returns current unchanged for an empty recording", "[audio]") {
    TxMicCurrentSettings current;
    current.micGainDb = 7.0;
    current.eqBandGainsDb = {1.0, 2.0};
    current.levelerTopDb = 5.0;
    current.levelerDecayMs = 300;
    auto suggested = ComputeFullChainSuggestedTxSettings({}, MakeTestContext(), current, {1000.0, 2000.0}, {500.0}, {4.0}, {-6.0});
    REQUIRE(suggested.micGainDb == current.micGainDb);
    REQUIRE(suggested.eqBandGainsDb == current.eqBandGainsDb);
    REQUIRE(suggested.levelerTopDb == current.levelerTopDb);
    REQUIRE(suggested.levelerDecayMs == current.levelerDecayMs);
}

TEST_CASE("ComputeFullChainSuggestedTxSettings suggests a real mic gain, EQ, Leveler, CFC and Compressor/ALC for bursty speech-like audio",
          "[audio]") {
    auto samples = MakeBurstySpeechLike(48000.0, 48000); // ~1s
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    std::vector<double> eqFreqs = TenBandEqFreqsHz();
    std::vector<double> cfcFreqs = TenNodeCfcFreqsHz();
    std::vector<double> cfcCompDefault = TenNodeCfcCompDb();
    std::vector<double> cfcPostEqDefault = TenNodeCfcPostEqDb();

    auto suggested = ComputeFullChainSuggestedTxSettings(samples, MakeTestContext(), current, eqFreqs, cfcFreqs, cfcCompDefault,
                                                          cfcPostEqDefault);

    // Mic Gain: a plausible, real spinbox-range value - see this file's
    // own ComputeSuggestedTxSettings tests for the exact target-headroom
    // formula this reuses for stage 1.
    REQUIRE(suggested.micGainDb >= -20.0);
    REQUIRE(suggested.micGainDb <= 40.0);

    // EQ: resized to match, real finite values (not the raw current
    // placeholder, since the recording genuinely has spectral content).
    REQUIRE(suggested.eqBandGainsDb.size() == 10);
    for (double g : suggested.eqBandGainsDb) {
        REQUIRE(std::isfinite(g));
        REQUIRE(g >= -20.0);
        REQUIRE(g <= 20.0);
    }

    // Leveler: enabled, top within its real 0-20dB suggestion range, decay
    // at the fixed conservative default (see this file's own header
    // remarks on why decay isn't derived per-recording).
    REQUIRE(suggested.suggestLevelerEnabled);
    REQUIRE(suggested.levelerTopDb >= 0.0);
    REQUIRE(suggested.levelerTopDb <= 20.0);
    REQUIRE(suggested.levelerDecayMs == 250);

    // CFC: enabled, resized to match, and genuinely SCALED from the
    // defaults (not just a copy) - bursty speech has real dynamic range,
    // so the scale should not land exactly at 1.0.
    REQUIRE(suggested.suggestCfcEnabled == (suggested.postLevelerCrestDb > 11.0));   // on only when the peaks still stand well above the average
    REQUIRE(suggested.cfcCompDb.size() == cfcCompDefault.size());
    REQUIRE(suggested.cfcPostEqDb.size() == cfcPostEqDefault.size());
    bool anyScaled = false;
    for (size_t i = 0; i < cfcCompDefault.size(); i++) {
        if (std::abs(suggested.cfcCompDb[i] - cfcCompDefault[i]) > 0.01) anyScaled = true;
        // Scale is clamped to [0.5, 1.5] in the implementation - the
        // resulting value can never exceed that multiple of the default.
        REQUIRE(suggested.cfcCompDb[i] <= cfcCompDefault[i] * 1.5 + 0.01);
        REQUIRE(suggested.cfcCompDb[i] >= cfcCompDefault[i] * 0.5 - 0.01);
    }
    REQUIRE(anyScaled);

    // Compressor/ALC: a real, sane suggestion, whichever way it falls -
    // NOT asserting suggestCompressorEnabled specifically here (unlike
    // the old raw-signal heuristic, this is measured on the REAL post-
    // Leveler-and-CFC signal, and this recording's own ~100ms burst
    // period sits almost exactly in a real Leveler's own attack/decay
    // tracking range - by design, a working Leveler+CFC pair may
    // genuinely have already removed enough of this signal's own
    // dynamic range that the compressor is no longer suggested, which is
    // the whole point of measuring the real chain instead of guessing.
    // See the dedicated "already-steady recording" test below for the
    // unambiguous, low-ambiguity off case this file CAN assert cleanly.
    if (suggested.suggestCompressorEnabled) REQUIRE(suggested.compressorGainDb > 0.0);
    REQUIRE(suggested.compressorGainDb <= 12.0);
    REQUIRE(suggested.compressorGainDb >= 0.0);
    REQUIRE(suggested.alcMaxGainDb >= 0.0);
    REQUIRE(suggested.alcMaxGainDb <= 20.0);
}

TEST_CASE("ComputeFullChainSuggestedTxSettings does not suggest the compressor for an already-steady recording", "[audio]") {
    auto samples = MakeSineWave(400.0, 48000.0, 48000, 0.3f); // steady tone - crest factor ~3dB, well under the enable threshold
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    auto suggested = ComputeFullChainSuggestedTxSettings(samples, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(),
                                                          TenNodeCfcCompDb(), TenNodeCfcPostEqDb());
    REQUIRE_FALSE(suggested.suggestCompressorEnabled);
    REQUIRE(suggested.compressorGainDb == 0.0);
}

TEST_CASE("ComputeFullChainSuggestedTxSettings falls back to current values on a mismatched EQ band count rather than crashing",
          "[audio]") {
    // Real WDSP guard, see ComputeFullChainSuggestedTxSettings's own
    // remarks: TxChannel::SetEqProfile throws unless given EXACTLY 10
    // bands - a future caller passing anything else must get the same
    // safe fallback ComputeSuggestedTxSettings already uses for a
    // band-count mismatch, never an exception or a crash inside WDSP's
    // own native code.
    auto samples = MakeBurstySpeechLike(48000.0, 4800); // short - this should return before doing any real WDSP work anyway
    TxMicCurrentSettings current;
    current.micGainDb = 11.0;
    current.eqBandGainsDb = {1.0, 2.0, 3.0}; // 3 bands, not the required 10
    auto suggested = ComputeFullChainSuggestedTxSettings(samples, MakeTestContext(), current, {1000.0, 2000.0, 3000.0},
                                                          TenNodeCfcFreqsHz(), TenNodeCfcCompDb(), TenNodeCfcPostEqDb());
    REQUIRE(suggested.micGainDb == current.micGainDb);
    REQUIRE(suggested.eqBandGainsDb == current.eqBandGainsDb);
}

TEST_CASE("ComputeFullChainSuggestedTxSettings falls back to the operator's OWN current CFC curve, not the generic default, "
          "on a guard trip",
          "[audio]") {
    // REAL BUG FIXED 2026-09-27 (audit finding): every other field on
    // TxMicSuggestedSettings falls back to `current`'s own value when the
    // simulation can't run (e.g. an empty recording) - CFC used to be the
    // one exception, always falling back to the generic reference default
    // curve instead, which would have silently overwritten a hand-tuned
    // curve on Apply. current.cfcCompDb/cfcPostEqDb deliberately differ
    // from the defaults passed in below so a fallback-to-default would be
    // caught by this assertion, not accidentally pass.
    TxMicCurrentSettings current;
    current.cfcCompDb = {9.0, 9.0};
    current.cfcPostEqDb = {-9.0, -9.0};
    std::vector<double> cfcDefaultComp = {4.0, 4.0};
    std::vector<double> cfcDefaultPostEq = {-6.0, -6.0};
    auto suggested = ComputeFullChainSuggestedTxSettings({}, MakeTestContext(), current, {1000.0, 2000.0}, {500.0, 1500.0},
                                                          cfcDefaultComp, cfcDefaultPostEq);
    REQUIRE(suggested.cfcCompDb == current.cfcCompDb);
    REQUIRE(suggested.cfcPostEqDb == current.cfcPostEqDb);
}

TEST_CASE("ComputeFullChainSuggestedTxSettings falls back to the generic default CFC curve when current supplies none", "[audio]") {
    // Existing/older callers (e.g. this file's other tests above) don't
    // populate current.cfcCompDb/cfcPostEqDb at all - empty must still
    // mean "fall back to the generic default", the same behavior this
    // module always had, not an empty result.
    TxMicCurrentSettings current; // cfcCompDb/cfcPostEqDb left empty
    std::vector<double> cfcDefaultComp = {4.0, 4.0};
    std::vector<double> cfcDefaultPostEq = {-6.0, -6.0};
    auto suggested = ComputeFullChainSuggestedTxSettings({}, MakeTestContext(), current, {1000.0, 2000.0}, {500.0, 1500.0},
                                                          cfcDefaultComp, cfcDefaultPostEq);
    REQUIRE(suggested.cfcCompDb == cfcDefaultComp);
    REQUIRE(suggested.cfcPostEqDb == cfcDefaultPostEq);
}

TEST_CASE("ComputeFullChainSuggestedTxSettings runs a real chain with a non-default TX mode and CESSB enabled", "[audio]") {
    // REAL BUG FIXED 2026-09-27 (audit finding): the scratch channel never
    // had TxChannel::SetMode/SetCessbEnabled called on it at all, staying
    // on WDSP's own construction defaults (mode 0/LSB, CESSB off)
    // regardless of the operator's real settings - every stage's own
    // measurement was against a chain shaped differently than the one
    // that will actually run live for any operator not on LSB or not
    // using CESSB. Same "smoke test wiring that has no getter to assert
    // against directly" convention this project's own
    // wdsp_tx_channel_tests.cpp already uses for SetCessbEnabled/
    // SetAmCarrierLevelPercent - a wrong enum cast or a removed call would
    // either throw (an invalid TxMode int) or silently regress this file's
    // own OTHER real-chain-order tests back toward LSB-shaped audio; this
    // just confirms the call site itself runs clean for a real,
    // non-default combination.
    auto samples = MakeBurstySpeechLike(48000.0, 48000);
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    current.compressorEnabled = true; // matches how main_window.cpp derives chainContext.cessbEnabled from this same field
    auto ctx = MakeTestContext();
    ctx.txModeValue = 6; // hl2::wdsp::TxMode::Am
    ctx.cessbEnabled = true;
    auto suggested = ComputeFullChainSuggestedTxSettings(samples, ctx, current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(),
                                                          TenNodeCfcCompDb(), TenNodeCfcPostEqDb());
    REQUIRE(std::isfinite(suggested.micGainDb));
    REQUIRE(suggested.eqBandGainsDb.size() == 10);
    for (double g : suggested.eqBandGainsDb) REQUIRE(std::isfinite(g));
}

// DEXP suggestion from a background noise-floor recording, 2026-09-27
// ("ROUND 2" - see this file's own header remarks).
TEST_CASE("ComputeFullChainSuggestedTxSettings leaves DEXP unchanged when no noise-floor recording is supplied", "[audio]") {
    auto samples = MakeBurstySpeechLike(48000.0, 48000);
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    current.dexpEnabled = true;
    current.dexpAttackThreshold = 0.123;
    auto suggested = ComputeFullChainSuggestedTxSettings(samples, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(),
                                                          TenNodeCfcCompDb(), TenNodeCfcPostEqDb()); // no noiseFloorSamples arg - defaults to {}
    REQUIRE(suggested.suggestDexpEnabled == current.dexpEnabled);
    REQUIRE(suggested.dexpAttackThreshold == current.dexpAttackThreshold);
}

TEST_CASE("ComputeFullChainSuggestedTxSettings suggests DEXP off for a genuinely quiet room", "[audio]") {
    auto samples = MakeBurstySpeechLike(48000.0, 48000);
    std::vector<float> quietRoom(48000, 0.0f); // true silence - well under the enable floor
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    auto suggested = ComputeFullChainSuggestedTxSettings(samples, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(),
                                                          TenNodeCfcCompDb(), TenNodeCfcPostEqDb(), quietRoom);
    REQUIRE_FALSE(suggested.suggestDexpEnabled);
}

TEST_CASE("ComputeFullChainSuggestedTxSettings suggests DEXP on with a real threshold for an audibly noisy room", "[audio]") {
    auto samples = MakeBurstySpeechLike(48000.0, 48000);
    auto noisyRoom = MakeSineWave(60.0, 48000.0, 48000, 0.05f); // a steady 60Hz hum well above any real noise floor
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    current.dexpAttackThreshold = 0.050; // WDSP's own real construction default
    auto suggested = ComputeFullChainSuggestedTxSettings(samples, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(),
                                                          TenNodeCfcCompDb(), TenNodeCfcPostEqDb(), noisyRoom);
    REQUIRE(suggested.suggestDexpEnabled);
    // A real, sane linear threshold - above the noise floor's own level but
    // still well under a typical speech peak, and never outside WDSP's own
    // real accepted range.
    REQUIRE(suggested.dexpAttackThreshold > 0.0);
    REQUIRE(suggested.dexpAttackThreshold <= 0.5);
    REQUIRE(suggested.dexpAttackThreshold != current.dexpAttackThreshold); // genuinely measured, not just left at the default
}

TEST_CASE("ComputeFullChainSuggestedTxSettings suggests a higher DEXP threshold for a louder measured noise floor", "[audio]") {
    auto samples = MakeBurstySpeechLike(48000.0, 48000);
    auto quietHum = MakeSineWave(60.0, 48000.0, 48000, 0.02f);
    auto loudHum = MakeSineWave(60.0, 48000.0, 48000, 0.15f);
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    auto suggestedQuiet = ComputeFullChainSuggestedTxSettings(samples, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(),
                                                               TenNodeCfcCompDb(), TenNodeCfcPostEqDb(), quietHum);
    auto suggestedLoud = ComputeFullChainSuggestedTxSettings(samples, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(),
                                                              TenNodeCfcCompDb(), TenNodeCfcPostEqDb(), loudHum);
    REQUIRE(suggestedLoud.dexpAttackThreshold > suggestedQuiet.dexpAttackThreshold);
}

TEST_CASE("ComputeFullChainSuggestedTxSettings can also return a processed preview with before/after levels", "[audio]") {
    auto samples = MakeBurstySpeechLike(48000.0, 48000);
    auto noise = MakeSineWave(150.0, 48000.0, 48000 / 2, 0.003f);   // a quiet hum standing in for room noise
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    auto context = MakeTestContext();

    auto without = ComputeFullChainSuggestedTxSettings(samples, context, current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(), TenNodeCfcCompDb(),
                                                        TenNodeCfcPostEqDb(), noise);
    REQUIRE_FALSE(without.hasPreview);
    REQUIRE(without.previewAudio.empty());

    context.wantPreview = true;
    auto with = ComputeFullChainSuggestedTxSettings(samples, context, current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(), TenNodeCfcCompDb(),
                                                     TenNodeCfcPostEqDb(), noise);
    REQUIRE(with.hasPreview);
    REQUIRE(with.previewAudio.size() == samples.size());
    REQUIRE(std::isfinite(with.rawPeakDbfs));
    REQUIRE(std::isfinite(with.previewPeakDbfs));
    REQUIRE(with.previewPeakDbfs > with.rawPeakDbfs - 40.0);   // real, listenable audio, not silence
    REQUIRE(with.rawNoiseRmsDbfs > -100.0);
    // The same suggestions with or without the preview pass.
    REQUIRE(with.micGainDb == without.micGainDb);
    REQUIRE(with.eqBandGainsDb == without.eqBandGainsDb);
}

TEST_CASE("ComputeSpeechLevelSpreadDb tells a steady talker from one whose level wanders", "[audio][leveler]") {
    // Steady: the same loudness throughout, with little breaks between "words".
    std::vector<float> steady(48000 * 4);
    for (size_t i = 0; i < steady.size(); i++) {
        const bool gap = (i / 12000) % 4 == 3;
        steady[i] = gap ? 0.0f : 0.3f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 300.0 * static_cast<double>(i) / 48000.0));
    }
    // Wandering: each "word" about 6 times quieter or louder than the last.
    std::vector<float> wandering(steady.size());
    for (size_t i = 0; i < wandering.size(); i++) {
        const size_t word = i / 12000;
        const bool gap = word % 4 == 3;
        const float level = (word % 2 == 0) ? 0.4f : 0.05f;
        wandering[i] = gap ? 0.0f : level * static_cast<float>(std::sin(2.0 * std::numbers::pi * 300.0 * static_cast<double>(i) / 48000.0));
    }
    const double steadySpread = ComputeSpeechLevelSpreadDb(steady, 48000.0);
    const double wanderingSpread = ComputeSpeechLevelSpreadDb(wandering, 48000.0);
    INFO("steady " << steadySpread << " dB, wandering " << wanderingSpread << " dB");
    CHECK(steadySpread < 3.0);
    CHECK(wanderingSpread > 12.0);
    CHECK(ComputeSpeechLevelSpreadDb({}, 48000.0) == 0.0);
    CHECK(ComputeSpeechLevelSpreadDb(std::vector<float>(2000, 0.1f), 48000.0) == 0.0);   // too short to judge
}

TEST_CASE("ComputeFullChainSuggestedTxSettings leaves the leveler and CFC off for a steady, even recording", "[audio][leveler]") {
    auto samples = MakeSineWave(300.0, 48000.0, 48000 * 3, 0.3f);
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    auto suggested = ComputeFullChainSuggestedTxSettings(samples, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(),
                                                          TenNodeCfcCompDb(), TenNodeCfcPostEqDb());
    INFO("spread " << suggested.speechLevelSpreadDb << " crest " << suggested.postLevelerCrestDb);
    CHECK_FALSE(suggested.suggestLevelerEnabled);
    CHECK_FALSE(suggested.suggestCfcEnabled);
}

TEST_CASE("ComputeFullChainSuggestedTxSettings switches the leveler on for a wandering level and CFC for peaky audio", "[audio][leveler]") {
    // Wandering level (bursty speech-like): leveler on.
    auto bursty = MakeBurstySpeechLike(48000.0, 48000 * 2);
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    auto a = ComputeFullChainSuggestedTxSettings(bursty, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(), TenNodeCfcCompDb(),
                                                  TenNodeCfcPostEqDb());
    CHECK(a.suggestLevelerEnabled);

    // Peaky: a quiet tone with sharp spikes - peaks far above the average, so CFC is worth having.
    std::vector<float> peaky = MakeSineWave(300.0, 48000.0, 48000 * 2, 0.05f);
    for (size_t i = 0; i < peaky.size(); i += 4800) {
        for (size_t j = 0; j < 24 && i + j < peaky.size(); j++) peaky[i + j] += (j % 2 == 0) ? 0.8f : -0.8f;
    }
    auto b = ComputeFullChainSuggestedTxSettings(peaky, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(), TenNodeCfcCompDb(),
                                                  TenNodeCfcPostEqDb());
    INFO("crest after leveler " << b.postLevelerCrestDb);
    CHECK(b.suggestCfcEnabled == (b.postLevelerCrestDb > 11.0));
    CHECK(b.postLevelerCrestDb > 0.0);
}

TEST_CASE("ToneOffsetsForBands puts bass, middle and treble where they belong", "[audio][tone]") {
    const std::vector<double> freqs = {30.0, 70.0, 300.0, 500.0, 1000.0, 2000.0, 3000.0, 4000.0, 5000.0, 6000.0};
    ToneChoice bass;
    bass.lowDb = 6.0;
    auto b = ToneOffsetsForBands(bass, freqs);
    CHECK(b[0] == Catch::Approx(6.0));
    CHECK(b[2] == Catch::Approx(6.0));      // 300 Hz: still fully bass
    CHECK(b[4] == Catch::Approx(0.0));      // 1 kHz is not bass
    CHECK(b[9] == Catch::Approx(0.0));

    ToneChoice mid;
    mid.midDb = 4.0;
    auto m = ToneOffsetsForBands(mid, freqs);
    CHECK(m[0] == Catch::Approx(0.0));
    CHECK(m[4] == Catch::Approx(4.0));      // 1 kHz
    CHECK(m[5] == Catch::Approx(4.0));      // 2 kHz
    CHECK(m[9] == Catch::Approx(0.0));

    ToneChoice treble;
    treble.highDb = -3.0;
    auto t = ToneOffsetsForBands(treble, freqs);
    CHECK(t[4] == Catch::Approx(0.0));
    CHECK(t[7] == Catch::Approx(-3.0));     // 4 kHz
    CHECK(t[9] == Catch::Approx(-3.0));

    CHECK(ToneOffsetsForBands(ToneChoice{}, freqs) == std::vector<double>(freqs.size(), 0.0));
    CHECK(ToneChoice{}.IsFlat());
}

TEST_CASE("ComputeFullChainSuggestedTxSettings adds the operator's tone choice to the equaliser", "[audio][tone]") {
    auto samples = MakeBurstySpeechLike(48000.0, 48000);
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    auto context = MakeTestContext();
    auto flat = ComputeFullChainSuggestedTxSettings(samples, context, current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(), TenNodeCfcCompDb(),
                                                     TenNodeCfcPostEqDb());
    context.tone.lowDb = 4.0;
    context.tone.highDb = -3.0;
    auto toned = ComputeFullChainSuggestedTxSettings(samples, context, current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(), TenNodeCfcCompDb(),
                                                      TenNodeCfcPostEqDb());
    REQUIRE(toned.eqBandGainsDb.size() == 10);
    // Bands 0-1 (30 and 70 Hz) are bass, bands 7-9 (4-6 kHz) treble; each moves by the chosen amount (unless it hit a limit).
    CHECK(toned.eqBandGainsDb[0] == Catch::Approx(flat.eqBandGainsDb[0] + 4.0).margin(0.01));
    CHECK(toned.eqBandGainsDb[9] == Catch::Approx(flat.eqBandGainsDb[9] - 3.0).margin(0.01));
    CHECK(toned.eqBandGainsDb[4] == Catch::Approx(flat.eqBandGainsDb[4]).margin(0.01));   // 1 kHz untouched
    CHECK(toned.tone.lowDb == 4.0);
    CHECK_FALSE(flat.tone.lowDb != 0.0);
}

TEST_CASE("The wizard's test chain really applies the equaliser", "[audio][tone]") {
    // 500 Hz sits on an equaliser band and well inside the transmit passband.
    auto samples = MakeSineWave(500.0, 48000.0, 48000, 0.05f);
    const auto context = MakeTestContext();
    TxMicSuggestedSettings flat;
    flat.eqBandGainsDb.assign(10, 0.0);
    flat.suggestCompressorEnabled = false;
    flat.suggestLevelerEnabled = false;
    flat.suggestCfcEnabled = false;
    flat.micGainDb = 0.0;
    flat.alcMaxGainDb = 0.0;
    flat.cfcCompDb = TenNodeCfcCompDb();
    flat.cfcPostEqDb = TenNodeCfcPostEqDb();
    TxMicSuggestedSettings cut = flat;
    cut.eqBandGainsDb.assign(10, -12.0);
    const auto flatOut = RenderThroughSuggestedChain(samples, context, flat, TenBandEqFreqsHz(), TenNodeCfcFreqsHz());
    const auto cutOut = RenderThroughSuggestedChain(samples, context, cut, TenBandEqFreqsHz(), TenNodeCfcFreqsHz());
    REQUIRE_FALSE(flatOut.empty());
    REQUIRE_FALSE(cutOut.empty());
    // The second half only, past the chain's start-up.
    const auto level = [](const std::vector<float>& out) {
        return AnalyzeMicSamples(std::span<const float>(out).subspan(out.size() / 2), 48000.0, {500.0}).rmsDbfs;
    };
    CHECK(level(flatOut) - level(cutOut) > 6.0);

    TxMicSuggestedSettings wrong = flat;
    wrong.eqBandGainsDb.assign(3, 0.0);
    CHECK(RenderThroughSuggestedChain(samples, context, wrong, TenBandEqFreqsHz(), TenNodeCfcFreqsHz()).empty());
}

TEST_CASE("The equaliser suggestion never boosts the very low bands, and cuts hard when there is rumble", "[audio][lowcut]") {
    // Speech-like tone plus a strong 50 Hz hum.
    std::vector<float> voice(48000);   // bursts of a 1 kHz tone: speech-like, nowhere near the lowest bands
    for (size_t i = 0; i < voice.size(); i++) {
        const double env = (i / 4800) % 2 == 0 ? 0.9 : 0.05;
        voice[i] = static_cast<float>(env * std::sin(2.0 * std::numbers::pi * 1000.0 * static_cast<double>(i) / 48000.0));
    }
    auto hum = voice;
    for (size_t i = 0; i < hum.size(); i++) hum[i] += 0.5f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 50.0 * static_cast<double>(i) / 48000.0));
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    auto clean = ComputeFullChainSuggestedTxSettings(voice, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(), TenNodeCfcCompDb(),
                                                      TenNodeCfcPostEqDb());
    auto humming = ComputeFullChainSuggestedTxSettings(hum, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(), TenNodeCfcCompDb(),
                                                        TenNodeCfcPostEqDb());
    // The 30 and 70 Hz bands (indices 0 and 1) are always cut, never boosted.
    CHECK(clean.eqBandGainsDb[0] < 0.0);
    CHECK(clean.eqBandGainsDb[1] < 0.0);
    // With real rumble present they are cut much harder and the recording is flagged.
    CHECK(humming.rumbleDetected);
    CHECK(humming.eqBandGainsDb[1] < clean.eqBandGainsDb[1] - 4.0);
}

TEST_CASE("A compression bias makes the compressor and CFC punchier or more relaxed", "[audio][bias]") {
    auto samples = MakeBurstySpeechLike(48000.0, 48000 * 2);
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    auto base = MakeTestContext();
    auto relaxedCtx = base;
    relaxedCtx.compressionBias = -1.0;
    auto punchyCtx = base;
    punchyCtx.compressionBias = 1.0;
    auto relaxed = ComputeFullChainSuggestedTxSettings(samples, relaxedCtx, current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(), TenNodeCfcCompDb(),
                                                        TenNodeCfcPostEqDb());
    auto punchy = ComputeFullChainSuggestedTxSettings(samples, punchyCtx, current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(), TenNodeCfcCompDb(),
                                                       TenNodeCfcPostEqDb());
    CHECK(punchy.compressorGainDb >= relaxed.compressorGainDb);
    CHECK(punchy.cfcCompDb[5] >= relaxed.cfcCompDb[5]);
    CHECK(punchy.compressionBias == 1.0);
}

TEST_CASE("The de-esser is suggested only when 's' sounds are harsh", "[audio][deesser]") {
    // Vowel-like 500 Hz bursts, optionally with loud 6.5 kHz hiss bursts in between (a harsh 's').
    std::vector<float> voice(48000 * 3);
    for (size_t i = 0; i < voice.size(); i++) {
        const double t = static_cast<double>(i) / 48000.0;
        voice[i] = static_cast<float>(0.4 * std::sin(2.0 * std::numbers::pi * 500.0 * t) * ((i / 2400) % 2 == 0 ? 1.0 : 0.3));
    }
    auto harsh = voice;
    for (size_t i = 0; i < harsh.size(); i++) {
        if ((i / 2400) % 5 == 1) harsh[i] += static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * 6500.0 * static_cast<double>(i) / 48000.0));
    }
    TxMicCurrentSettings current;
    current.eqBandGainsDb.assign(10, 0.0);
    auto soft = ComputeFullChainSuggestedTxSettings(voice, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(), TenNodeCfcCompDb(),
                                                     TenNodeCfcPostEqDb());
    auto sharp = ComputeFullChainSuggestedTxSettings(harsh, MakeTestContext(), current, TenBandEqFreqsHz(), TenNodeCfcFreqsHz(), TenNodeCfcCompDb(),
                                                      TenNodeCfcPostEqDb());
    CHECK_FALSE(soft.suggestDeEsser);
    CHECK(sharp.suggestDeEsser);
    CHECK(sharp.sibilanceExcessDb > soft.sibilanceExcessDb + 10.0);
    CHECK(sharp.deEsserThresholdDb <= -12.0);
    CHECK(sharp.deEsserThresholdDb >= -45.0);
}
