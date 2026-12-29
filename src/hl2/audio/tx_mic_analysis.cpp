#include "hl2/audio/tx_mic_analysis.hpp"
#include "hl2/audio/tx_noise_reducer.hpp"

#include "hl2/audio/biquad.hpp"
#include "hl2/wdsp/wdsp_tx_channel.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::audio {

namespace {
// Target peak headroom for the suggested Mic Gain - comfortable margin
// below 0dBFS (clipping) for a live voice signal with natural dynamics,
// not a hard technical derivation from any reference implementation (there
// isn't one for this - no existing "auto mic level" feature anywhere
// to match against).
constexpr double kTargetPeakDbfs = kWizardRecommendedPeakDbfs;   // (tx_mic_analysis.hpp: the TX microphone meter uses the same number)

// Raw, unprocessed speech typically shows more than this much peak-to-
// average spread; below it, compression has little to correct.
constexpr double kCompressorEnableCrestDb = 12.0;
// Crest factor a light compressor amount is calibrated against - the
// suggested gain grows from 0 starting at this crest level.
constexpr double kCompressorBaselineCrestDb = 8.0;
constexpr double kCompressorCrestToGainDb = 0.8; // dB of suggested compressor gain per dB of crest factor above baseline
constexpr double kCompressorGainCapDb = 12.0; // stays well under the slider's own 20dB ceiling - a conservative first-cut suggestion, not a maxed-out one

constexpr double kAlcMaxGainNudgeDb = 1.0; // small bump when compression is suggested, matching a compressor needing a bit more ALC ceiling to have room to work

// EQ correction: only partially flattens each band toward the recording's
// own average (not a full flatten-to-zero-tilt) so a short/noisy sample
// can't swing the curve hard, and the per-band delta itself is capped
// before being added to whatever the user's current value already is.
constexpr double kEqCorrectionStrength = 0.5;
constexpr double kEqMaxCorrectionDb = 6.0;

constexpr double kMicGainMinDb = -20.0;
constexpr double kMicGainMaxDb = 40.0;
constexpr double kAlcMaxGainMinDb = 0.0;
constexpr double kAlcMaxGainMaxDb = 20.0;
constexpr double kEqGainMinDb = -20.0;
constexpr double kEqGainMaxDb = 20.0;

// Leveler Top suggestion, 2026-09-27 - a first-cut heuristic (same
// "conservative, named constants, never claims authority" posture as
// every other suggestion in this file), not derived from any reference
// implementation's own factory value (WDSP's Leveler is a "wcpAGC"-style
// automatic gain stage, the same shape as RX AGC but for TX audio, so
// this targets a nominal AVERAGE level the way RX AGC's own threshold
// does, rather than mic gain's own PEAK headroom target).
constexpr double kLevelerTargetRmsDbfs = -18.0;
constexpr double kLevelerTopMinDb = 0.0;
constexpr double kLevelerTopMaxDb = 20.0;
constexpr int kLevelerDecayMsDefault = 250; // WDSP's own real construction-adjacent value already used elsewhere in this app - not derived per-recording, see this file's own header remarks on why

// CFC scale suggestion, 2026-09-27 - scales the reference-matched default
// curve's own depths uniformly rather than redesigning its shape (see
// this file's own header remarks). kCfcNominalCrestDb is the crest factor
// the default curve's own depths are assumed tuned around (the same
// "typical processed speech" ballpark kCompressorBaselineCrestDb already
// uses elsewhere in this file) - more crest factor than that after the
// Leveler has already run means the recording still has more peak-to-
// average spread than the default curve expects, so scale its depths up;
// less means scale down.
// Leveler: only when your level wanders (see ComputeSpeechLevelSpreadDb). CFC: only when the peaks still stand well above the average.
constexpr double kLevelerNeededSpreadDb = 8.0;
// Low cut: equaliser bands below this are cut a little always (nothing for speech there), a lot when the recording is full of rumble.
constexpr double kLowCutBelowHz = 100.0;
constexpr double kLowCutSoftDb = 3.0;
constexpr double kLowCutHardDb = 12.0;
constexpr double kRumbleAboveAverageDb = -6.0;   // a low band within 6 dB of the average band level counts as rumble
constexpr double kCfcNeededCrestDb = 11.0;
constexpr double kCfcNominalCrestDb = 10.0;
constexpr double kCfcScalePerCrestDb = 0.08; // fractional scale change per dB of crest factor away from nominal
constexpr double kCfcScaleMin = 0.5;
constexpr double kCfcScaleMax = 1.5;

// Live mic-level guidance, 2026-09-27 ("ROUND 2" - see this file's own
// header remarks) - conservative, named-constant thresholds, same posture
// as everything else in this file. TooHot leaves real headroom below
// actual 0dBFS clipping (natural speech peaks can spike several dB above
// a sustained level) - waiting until sample values literally clip would
// already be too late for the operator to react to live. TooQuiet is
// comfortably above the noise floor of a cheap/quiet mic but still well
// under any reasonable target - below it, no amount of downstream digital
// Mic Gain recovers a clean signal without also raising the mic's own
// self-noise proportionally.
constexpr double kMicLevelTooHotDbfs = kWizardTooHotPeakDbfs;
constexpr double kMicLevelTooQuietDbfs = -30.0;

// Adaptive recording length, 2026-09-27 ("ROUND 2") - see
// ComputeActiveSpeechRatio/ShouldExtendRecording's own header remarks.
// kActiveSpeechThresholdFactor: samples at or above this fraction of the
// recording's own peak count as "active speech" - well below a typical
// syllable's own level but well above room-tone/breath-noise-only
// stretches, without needing real spectral voice-activity detection.
// kTargetActiveSpeechRatio: stop extending once at least this fraction of
// the recording is active - a real speech recording with natural pauses
// still easily clears this; a recording that's mostly silence (a nervous/
// quiet talker, or long pauses) does not, and gets extended instead.
constexpr double kActiveSpeechThresholdFactor = 0.1; // -20dB below the recording's own peak
constexpr double kTargetActiveSpeechRatio = 0.30;

// DEXP suggestion from a background noise-floor recording, 2026-09-27
// ("ROUND 2" - see this file's own header remarks). kDexpThresholdMarginDb:
// headroom above the measured noise floor's own RMS before the gate
// should open - real speech sits far enough above typical room noise that
// this margin rarely risks clipping words, while still comfortably
// clearing the noise floor itself. kDexpEnableFloorDbfs: below this, the
// room is already so quiet there's nothing meaningful to gate out, so the
// suggestion leaves DEXP off rather than enabling it for no real benefit.
// Threshold bounds mirror WDSP's own real "0.0-30.0dB" comment range
// (SetDexpAttackThreshold's own remarks, wdsp_tx_channel.hpp) converted to
// linear amplitude.
constexpr double kDexpThresholdMarginDb = 10.0;
constexpr double kDexpEnableFloorDbfs = -55.0;
// Noise reduction is worth having for fainter noise than a gate is (it works on the voice itself, not just between words).
constexpr double kNoiseReductionEnableFloorDbfs = -62.0;
constexpr double kNoiseReductionDepthMinDb = 8.0;
constexpr double kNoiseReductionDepthMaxDb = 20.0;
constexpr double kDexpThresholdMinLinear = 0.01;
constexpr double kDexpThresholdMaxLinear = 0.5;

// Reserved TxChannel index for this module's own private, offline
// simulation instances - never used by any real, live channel (main_window.cpp's
// own real RX1/TX/RX2 use 0/1/2) - see ComputeFullChainSuggestedTxSettings's
// own remarks for why a scratch channel is constructed at all.
//
// REAL BUG FOUND AND FIXED 2026-09-27 (SIGSEGV, live-reproduced by this
// module's own unit tests): WDSP's own vendored source hard-codes
// `#define MAX_CHANNELS 32` and a fixed-size global `txa[MAX_CHANNELS]`
// array (third_party/wdsp/Source/comm.h/TXA.c) - every per-channel WDSP
// call indexes straight into that array with NO bounds check at all. The
// original value here (900) indexed miles past the real 32-slot array on
// every single call, corrupting unrelated memory - undefined behavior
// that happened to run far enough to crash on a real 10-band/10-node
// configuration rather than failing immediately. Valid range is 0-31;
// this app's own real live channels only ever use 0/1/2 (RX1/TX/RX2).
constexpr int kScratchChannelIndex = 29;

[[nodiscard]] double LinearToDbfs(double linear) { return linear > 0.0 ? 20.0 * std::log10(linear) : -100.0; }
[[nodiscard]] double DbToLinear(double db) { return std::pow(10.0, db / 20.0); }

// The same peak/RMS/crest-factor/per-band-energy measurement
// AnalyzeMicSamples always did, factored out so
// ComputeFullChainSuggestedTxSettings can re-run it on the REAL,
// progressively-processed signal at each stage instead of only once on
// the raw recording.
[[nodiscard]] TxMicAnalysisResult MeasureSamples(std::span<const float> samples, double sampleRateHz,
                                                  const std::vector<double>& eqBandFreqsHz) {
    TxMicAnalysisResult result;
    if (samples.empty() || sampleRateHz <= 0.0) return result;

    double peak = 0.0;
    double sumSq = 0.0;
    for (float s : samples) {
        double a = std::abs(static_cast<double>(s));
        peak = std::max(peak, a);
        sumSq += static_cast<double>(s) * static_cast<double>(s);
    }
    double rms = std::sqrt(sumSq / static_cast<double>(samples.size()));
    result.peakDbfs = LinearToDbfs(peak);
    result.rmsDbfs = LinearToDbfs(rms);
    result.crestFactorDb = result.peakDbfs - result.rmsDbfs;

    if (eqBandFreqsHz.empty()) return result;

    const double nyquist = sampleRateHz / 2.0;
    result.bandEnergyDb.resize(eqBandFreqsHz.size(), -100.0);
    for (size_t i = 0; i < eqBandFreqsHz.size(); i++) {
        // Guards a band request at/above Nyquist (e.g. a 16kHz RX EQ band at
        // an 8kHz-or-lower capture rate) from feeding MakeBandpass an
        // out-of-range coefficient - clamps into the top of the real
        // passband instead of silently producing garbage.
        double freq = std::clamp(eqBandFreqsHz[i], 20.0, nyquist * 0.95);
        Biquad filter;
        filter.SetCoeffs(MakeBandpass(sampleRateHz, freq, /*q=*/1.0));
        double bandSumSq = 0.0;
        for (float s : samples) {
            float y = filter.ProcessSample(s);
            bandSumSq += static_cast<double>(y) * static_cast<double>(y);
        }
        double bandRms = std::sqrt(bandSumSq / static_cast<double>(samples.size()));
        result.bandEnergyDb[i] = LinearToDbfs(bandRms);
    }

    return result;
}
// Sibilance (2026-10-09): 50 ms frames; among the voiced ones, compare the 95th-percentile level of the 6.5 kHz band with the median overall level.
constexpr double kSibilanceHarshExcessDb = -5.0;
constexpr double kDeEsserThresholdBelowPeakDb = 4.0;
struct SibilanceStats { double excessDb = -100.0; double bandP95Dbfs = -100.0; };
SibilanceStats MeasureSibilance(std::span<const float> samples, double sampleRateHz) {
    SibilanceStats out;
    const size_t frame = static_cast<size_t>(sampleRateHz * 0.05);
    if (frame < 16 || samples.size() < frame * 8) return out;
    Biquad band;
    band.SetCoeffs(MakeBandpass(sampleRateHz, std::min(6500.0, sampleRateHz * 0.45), 1.0));
    std::vector<double> wideDb, bandDb;
    for (size_t start = 0; start + frame <= samples.size(); start += frame) {
        double wide = 0.0, narrow = 0.0;
        for (size_t i = start; i < start + frame; i++) {
            const double x = samples[i];
            const double y = band.ProcessSample(samples[i]);
            wide += x * x;
            narrow += y * y;
        }
        wideDb.push_back(LinearToDbfs(std::sqrt(wide / frame)));
        bandDb.push_back(LinearToDbfs(std::sqrt(narrow / frame)));
    }
    const double loudest = *std::max_element(wideDb.begin(), wideDb.end());
    std::vector<double> voicedWide, voicedBand;
    for (size_t i = 0; i < wideDb.size(); i++) {
        if (wideDb[i] > loudest - 30.0) { voicedWide.push_back(wideDb[i]); voicedBand.push_back(bandDb[i]); }
    }
    if (voicedWide.size() < 8) return out;
    std::sort(voicedWide.begin(), voicedWide.end());
    std::sort(voicedBand.begin(), voicedBand.end());
    const double medianWide = voicedWide[voicedWide.size() / 2];
    out.bandP95Dbfs = voicedBand[static_cast<size_t>(voicedBand.size() * 0.95)];
    out.excessDb = out.bandP95Dbfs - medianWide;
    return out;
}
} // namespace

TxMicAnalysisResult AnalyzeMicSamples(std::span<const float> samples, double sampleRateHz,
                                       const std::vector<double>& eqBandFreqsHz) {
    return MeasureSamples(samples, sampleRateHz, eqBandFreqsHz);
}

MicLevelAssessment AssessMicLevel(double peakDbfs) {
    if (peakDbfs > kMicLevelTooHotDbfs) return MicLevelAssessment::TooHot;
    if (peakDbfs < kMicLevelTooQuietDbfs) return MicLevelAssessment::TooQuiet;
    return MicLevelAssessment::Good;
}

double ComputeActiveSpeechRatio(std::span<const float> samples) {
    if (samples.empty()) return 0.0;
    double peak = 0.0;
    for (float s : samples) peak = std::max(peak, static_cast<double>(std::abs(s)));
    if (peak <= 0.0) return 0.0;
    double activeThreshold = peak * kActiveSpeechThresholdFactor;
    size_t activeCount = 0;
    for (float s : samples) {
        if (static_cast<double>(std::abs(s)) >= activeThreshold) activeCount++;
    }
    return static_cast<double>(activeCount) / static_cast<double>(samples.size());
}

double ComputeSpeechLevelSpreadDb(std::span<const float> samples, double sampleRateHz) {
    if (sampleRateHz <= 0.0) return 0.0;
    const size_t slice = static_cast<size_t>(sampleRateHz * 0.050);
    if (slice == 0 || samples.size() < slice * 8) return 0.0;
    std::vector<double> levelsDb;
    for (size_t start = 0; start + slice <= samples.size(); start += slice) {
        double sumSq = 0.0;
        for (size_t i = 0; i < slice; ++i) sumSq += static_cast<double>(samples[start + i]) * samples[start + i];
        levelsDb.push_back(LinearToDbfs(std::sqrt(sumSq / static_cast<double>(slice))));
    }
    const double loudest = *std::max_element(levelsDb.begin(), levelsDb.end());
    std::vector<double> speech;
    for (double db : levelsDb) {
        if (db > loudest - 30.0) speech.push_back(db);   // the quiet gaps between words and sentences do not count
    }
    if (speech.size() < 8) return 0.0;
    std::sort(speech.begin(), speech.end());
    const double low = speech[speech.size() / 10];
    const double high = speech[speech.size() * 9 / 10];
    return high - low;
}

std::vector<double> ToneOffsetsForBands(const ToneChoice& tone, const std::vector<double>& bandFreqsHz) {
    // Weight of each region at a frequency, linear in log frequency between the breakpoints.
    auto ramp = [](double f, double f0, double f1) {   // 0 at or below f0, 1 at or above f1
        if (f <= f0) return 0.0;
        if (f >= f1) return 1.0;
        return std::log(f / f0) / std::log(f1 / f0);
    };
    std::vector<double> out(bandFreqsHz.size(), 0.0);
    for (size_t i = 0; i < bandFreqsHz.size(); ++i) {
        const double f = std::max(bandFreqsHz[i], 1.0);
        const double low = 1.0 - ramp(f, 300.0, 700.0);
        const double high = ramp(f, 2500.0, 3500.0);
        const double mid = ramp(f, 300.0, 700.0) * (1.0 - ramp(f, 2500.0, 3500.0));
        out[i] = low * tone.lowDb + mid * tone.midDb + high * tone.highDb;
    }
    return out;
}

bool ShouldExtendRecording(std::span<const float> samplesSoFar, double sampleRateHz, double maxSeconds) {
    if (sampleRateHz <= 0.0) return false;
    double currentSeconds = static_cast<double>(samplesSoFar.size()) / sampleRateHz;
    if (currentSeconds >= maxSeconds) return false;
    return ComputeActiveSpeechRatio(samplesSoFar) < kTargetActiveSpeechRatio;
}

TxMicSuggestedSettings ComputeSuggestedTxSettings(const TxMicAnalysisResult& analysis, const TxMicCurrentSettings& current) {
    TxMicSuggestedSettings out;

    // REAL BUG FIXED 2026-09-01 (user-reported, live-reproduced - Mic Gain
    // got suggested/applied at 40dB, the hard ceiling, then heavy ALC/
    // Compressor gain reduction on speech was misread as an inverted mic
    // meter): the samples AnalyzeMicSamples receives are captured PRE-DSP
    // (the mic-capture callback's own tap point, main_window.cpp - before
    // TxChannel::Process()/SetPanelGain1 ever runs) - completely RAW,
    // UNGAINED microphone input, regardless of whatever Mic Gain happened
    // to be set at recording time. analysis.peakDbfs therefore already IS
    // the answer to "how loud is this mic with zero gain applied" - the
    // target-relative delta below is the correct ABSOLUTE suggested gain
    // outright. The original version added this delta ON TOP OF
    // current.micGainDb, as if the recording already had that gain baked
    // in - double-counting it, and on real hardware with a normally-quiet
    // raw mic signal, overshooting straight to the 40dB clamp.
    out.micGainDb = std::clamp(kTargetPeakDbfs - analysis.peakDbfs, kMicGainMinDb, kMicGainMaxDb);

    out.suggestCompressorEnabled = analysis.crestFactorDb > kCompressorEnableCrestDb;
    double suggestedCompGain = (analysis.crestFactorDb - kCompressorBaselineCrestDb) * kCompressorCrestToGainDb;
    out.compressorGainDb = std::clamp(suggestedCompGain, 0.0, kCompressorGainCapDb);

    out.alcMaxGainDb = out.suggestCompressorEnabled
                                ? std::clamp(current.alcMaxGainDb + kAlcMaxGainNudgeDb, kAlcMaxGainMinDb, kAlcMaxGainMaxDb)
                                : current.alcMaxGainDb;

    out.eqBandGainsDb.resize(current.eqBandGainsDb.size());
    if (!analysis.bandEnergyDb.empty() && analysis.bandEnergyDb.size() == current.eqBandGainsDb.size()) {
        double avgBandDb = 0.0;
        for (double db : analysis.bandEnergyDb) avgBandDb += db;
        avgBandDb /= static_cast<double>(analysis.bandEnergyDb.size());

        for (size_t i = 0; i < current.eqBandGainsDb.size(); i++) {
            double correction = -(analysis.bandEnergyDb[i] - avgBandDb) * kEqCorrectionStrength;
            correction = std::clamp(correction, -kEqMaxCorrectionDb, kEqMaxCorrectionDb);
            out.eqBandGainsDb[i] = std::clamp(current.eqBandGainsDb[i] + correction, kEqGainMinDb, kEqGainMaxDb);
        }
    } else {
        out.eqBandGainsDb = current.eqBandGainsDb; // band-count mismatch or no analysis data - leave EQ untouched rather than guess
    }

    return out;
}

namespace {

// Runs a recording through a FRESH scratch TxChannel set up from `context` and then by `configure`, returning the listenable post-chain audio.
template <typename Configure>
std::vector<float> RunScratchChain(std::span<const float> input, const TxMicChainContext& context, double micGainDb, const Configure& configure) {
    const size_t blockSize = static_cast<size_t>(context.bufferSize);
    hl2::wdsp::TxChannel channel(kScratchChannelIndex, static_cast<int>(context.sampleRateHz), context.bufferSize);
    // REAL BUGS FIXED 2026-09-27 (audit finding): neither of these was
    // ever set on the scratch channel, which stayed at WDSP's own
    // construction defaults (mode 0/LSB; CESSB off) regardless of the
    // operator's real settings - every stage's own measurement was
    // against a chain shaped differently than the one that will
    // actually run live, for any operator not on LSB or not using
    // CESSB. Both replicated at their real current state, same as
    // every other "faithfully replicate, don't newly suggest" field in
    // TxMicChainContext (DEXP above, bandwidth below).
    channel.SetMode(static_cast<hl2::wdsp::TxMode>(context.txModeValue));
    channel.SetCessbEnabled(context.cessbEnabled);
    channel.SetFilterBandwidth(context.txFilterLowHz, context.txFilterHighHz);
    channel.SetDexpDetectorTau(context.dexpDetectorTauMs / 1000.0);
    channel.SetDexpAttackTime(context.dexpAttackMs / 1000.0);
    channel.SetDexpReleaseTime(context.dexpReleaseMs / 1000.0);
    channel.SetDexpHoldTime(context.dexpHoldMs / 1000.0);
    channel.SetDexpExpansionRatio(context.dexpExpansionRatio);
    channel.SetDexpHysteresisRatio(context.dexpHysteresisRatio);
    channel.SetDexpAttackThreshold(context.dexpAttackThreshold);
    channel.SetDexpEnabled(context.dexpEnabled);
    channel.SetPanelGain1(DbToLinear(micGainDb));
    configure(channel);

    std::vector<float> processed;
    processed.reserve(input.size());
    std::vector<float> block(blockSize);
    size_t pos = 0;
    while (pos < input.size()) {
        size_t n = std::min(blockSize, input.size() - pos);
        std::copy(input.begin() + static_cast<long>(pos), input.begin() + static_cast<long>(pos + n), block.begin());
        std::fill(block.begin() + static_cast<long>(n), block.end(), 0.0f);
        hl2::wdsp::IqBuffers iq = channel.Process(block);
        processed.insert(processed.end(), iq.I.begin(), iq.I.begin() + static_cast<long>(n));
        pos += n;
    }
    return processed;
}

// The equaliser curve AND its switch: WDSP starts with the TX equaliser off (2026-12-03: the switch was missing, so nothing here saw the curve).
void LoadEqualiser(hl2::wdsp::TxChannel& ch, const std::vector<double>& freqsHz, const std::vector<double>& gainsDb) {
    ch.SetEqProfile(0.0, freqsHz, gainsDb);
    ch.SetEqEnabled(true);
}

// CFC as Apply sets it: the post-equaliser goes on with it.
void LoadCfc(hl2::wdsp::TxChannel& ch, bool enabled, const std::vector<double>& freqsHz, const std::vector<double>& compDb, const std::vector<double>& postEqDb) {
    ch.SetCfcEnabled(enabled);
    ch.SetCfcProfile(freqsHz, compDb, postEqDb);
    // The curves as the app builds them on air: after the profile, weights before enabling.
    const std::vector<double> weights(freqsHz.size(), 4.0);
    ch.InitCfcCompCurve();
    ch.SetCfcCompWeights(weights);
    ch.InitCfcPostEqCurve();
    ch.SetCfcPostEqWeights(weights);
    ch.SetCfcPostEqEnabled(enabled);
}

// Every suggested setting at once.
void LoadSuggestion(hl2::wdsp::TxChannel& ch, const TxMicSuggestedSettings& s, const std::vector<double>& eqFreqsHz, const std::vector<double>& cfcFreqsHz) {
    LoadEqualiser(ch, eqFreqsHz, s.eqBandGainsDb);
    ch.SetLevelerEnabled(s.suggestLevelerEnabled);
    ch.SetLevelerTop(s.levelerTopDb);
    ch.SetLevelerDecay(s.levelerDecayMs);
    LoadCfc(ch, s.suggestCfcEnabled, cfcFreqsHz, s.cfcCompDb, s.cfcPostEqDb);
    ch.SetCompressorEnabled(s.suggestCompressorEnabled);
    ch.SetCompressorGain(s.compressorGainDb);
    ch.SetAlcMaxGain(s.alcMaxGainDb);
    ch.SetDexpAttackThreshold(s.dexpAttackThreshold);
    ch.SetDexpEnabled(s.suggestDexpEnabled);
}

} // namespace

std::vector<float> RenderThroughSuggestedChain(std::span<const float> input, const TxMicChainContext& context, const TxMicSuggestedSettings& suggested,
                                               const std::vector<double>& eqBandFreqsHz, const std::vector<double>& cfcFrequenciesHz) {
    if (input.empty() || context.sampleRateHz <= 0.0 || context.bufferSize <= 0 || eqBandFreqsHz.size() != 10 || suggested.eqBandGainsDb.size() != 10 ||
        cfcFrequenciesHz.size() < 2 || suggested.cfcCompDb.size() != cfcFrequenciesHz.size() || suggested.cfcPostEqDb.size() != cfcFrequenciesHz.size())
        return {};
    return RunScratchChain(input, context, suggested.micGainDb,
                           [&](hl2::wdsp::TxChannel& ch) { LoadSuggestion(ch, suggested, eqBandFreqsHz, cfcFrequenciesHz); });
}

TxMicSuggestedSettings ComputeFullChainSuggestedTxSettings(std::span<const float> rawMicSamples, const TxMicChainContext& context,
                                                            const TxMicCurrentSettings& current, const std::vector<double>& eqBandFreqsHz,
                                                            const std::vector<double>& cfcFrequenciesHz,
                                                            const std::vector<double>& cfcDefaultCompDb,
                                                            const std::vector<double>& cfcDefaultPostEqDb,
                                                            std::span<const float> noiseFloorSamples) {
    TxMicSuggestedSettings out;
    // Fallback: current's own values unchanged, in case an early return
    // below fires (empty recording, bad context) - never a guess.
    out.micGainDb = current.micGainDb;
    if (context.sampleRateHz > 0.0) {
        const SibilanceStats sib = MeasureSibilance(rawMicSamples, context.sampleRateHz);
        out.sibilanceExcessDb = sib.excessDb;
        out.suggestDeEsser = sib.excessDb > kSibilanceHarshExcessDb;
        out.deEsserThresholdDb = std::clamp(sib.bandP95Dbfs - kDeEsserThresholdBelowPeakDb, -45.0, -12.0);
    }
    // DEXP - measured from a SEPARATE recording (noiseFloorSamples), so it
    // runs independently of the main recording's own guards below (an
    // empty/invalid MAIN recording must not also throw away a perfectly
    // good noise-floor measurement, and vice versa).
    out.suggestDexpEnabled = current.dexpEnabled;
    out.dexpAttackThreshold = current.dexpAttackThreshold;
    if (!noiseFloorSamples.empty() && context.sampleRateHz > 0.0) {
        // eqBandFreqsHz here too (not {}) - captures the noise floor's own
        // per-band spectral shape alongside its overall RMS, see
        // noiseFloorBandEnergyDb's own remarks (tx_mic_analysis.hpp) for
        // why/what future use this is for.
        auto noiseStats = MeasureSamples(noiseFloorSamples, context.sampleRateHz, eqBandFreqsHz);
        out.suggestDexpEnabled = noiseStats.rmsDbfs > kDexpEnableFloorDbfs;
        double thresholdDb = noiseStats.rmsDbfs + kDexpThresholdMarginDb;
        out.dexpAttackThreshold = std::clamp(DbToLinear(thresholdDb), kDexpThresholdMinLinear, kDexpThresholdMaxLinear);
        out.noiseFloorBandEnergyDb = noiseStats.bandEnergyDb;
        const NoiseProfile profile = LearnNoiseProfile(noiseFloorSamples);
        if (profile.Valid()) {
            out.noiseProfilePower = profile.power;
            out.suggestNoiseReduction = noiseStats.rmsDbfs > kNoiseReductionEnableFloorDbfs;
            out.noiseReductionDepthDb = std::clamp(10.0 + (noiseStats.rmsDbfs - kNoiseReductionEnableFloorDbfs) * 0.4,
                                                    kNoiseReductionDepthMinDb, kNoiseReductionDepthMaxDb);
        }
    }
    out.suggestCompressorEnabled = current.compressorEnabled;
    out.compressorGainDb = current.compressorGainDb;
    out.alcMaxGainDb = current.alcMaxGainDb;
    out.eqBandGainsDb = current.eqBandGainsDb;
    out.suggestLevelerEnabled = current.levelerEnabled;
    out.levelerTopDb = current.levelerTopDb;
    out.levelerDecayMs = current.levelerDecayMs;
    out.suggestCfcEnabled = current.cfcEnabled;
    // REAL BUG FIXED 2026-09-27 (audit finding): this used to always fall
    // back to the generic reference default curve, unlike every other
    // field on this page which falls back to the operator's own current
    // value. current.cfcCompDb/cfcPostEqDb is empty only when the caller
    // didn't supply it (existing unit tests, or a caller with no CFC UI at
    // all) - real app callers now populate it from the operator's actual
    // live CFC spin values, so a guard-trip here (empty recording, bad
    // context, size mismatch) no longer silently overwrites a hand-tuned
    // curve with generic defaults.
    out.cfcCompDb = current.cfcCompDb.empty() ? cfcDefaultCompDb : current.cfcCompDb;
    out.cfcPostEqDb = current.cfcPostEqDb.empty() ? cfcDefaultPostEqDb : current.cfcPostEqDb;

    if (rawMicSamples.empty() || context.sampleRateHz <= 0.0 || context.bufferSize <= 0) return out;

    // Real WDSP calls this drives have real fixed-size requirements this
    // module must respect (TxChannel::SetEqProfile throws unless given
    // EXACTLY 10 bands - confirmed directly in its own real signature
    // check; CFC's own SetTXACFCOMPprofile is not similarly guarded but
    // its own curve-fitting math is not safe with too few nodes either -
    // see this project's own real-hardware-verified default: exactly 10
    // nodes, radio_constants.hpp's kCfcNodeCount). This app's own real
    // caller always passes correctly-sized arrays (kTxEqFrequenciesHz/
    // kCfcDefaultFrequenciesHz, both 10 elements) - this guard exists so a
    // future caller passing anything else gets the same safe "leave
    // untouched, don't guess" fallback ComputeSuggestedTxSettings already
    // uses for a band-count mismatch, not an exception or a crash inside
    // WDSP's own native code.
    if (eqBandFreqsHz.size() != 10 || current.eqBandGainsDb.size() != 10) return out;
    if (cfcFrequenciesHz.size() != cfcDefaultCompDb.size() || cfcFrequenciesHz.size() != cfcDefaultPostEqDb.size() ||
        cfcFrequenciesHz.size() < 2)
        return out;

    // Runs the full recording through a FRESH scratch TxChannel configured
    // by `configure`, returning the real, listenable post-chain audio
    // (`out.I` - see this file's own header remarks for why that is
    // genuine audio, not modulated RF, at every point in this chain).
    // Rebuilt from scratch every call rather than reused so each stage's
    // measurement reflects a clean run from the start of the recording,
    // not whatever internal filter/envelope state a previous partial run
    // left behind.
    auto runChainOn = [&](std::span<const float> input, const auto& configure) -> std::vector<float> {
        return RunScratchChain(input, context, out.micGainDb, configure);
    };
    auto runChain = [&](const auto& configure) { return runChainOn(rawMicSamples, configure); };

    // Stage 1: Mic Gain, from the RAW recording's own peak (identical
    // reasoning to ComputeSuggestedTxSettings's own remarks above - the
    // recording is captured pre-DSP, so this is an absolute target, not a
    // delta on top of current.micGainDb).
    auto rawStats = MeasureSamples(rawMicSamples, context.sampleRateHz, {});
    out.micGainDb = std::clamp(kTargetPeakDbfs - rawStats.peakDbfs, kMicGainMinDb, kMicGainMaxDb);

    // Stage 2: Graphic EQ, measured on the REAL post-DEXP/Mic-Gain/Phase-
    // Rotator audio (flat EQ, Leveler/CFC/Compressor/ALC all still at
    // neutral/off so nothing downstream colors this measurement yet).
    // Phase Rotator itself is not simulated here (see this file's own
    // header remarks) - it has no simple enable+magnitude worth
    // replicating for level/spectral measurement purposes.
    out.eqBandGainsDb.assign(current.eqBandGainsDb.size(), 0.0);
    out.tone = context.tone;
    out.compressionBias = context.compressionBias;
    const std::vector<double> toneOffsets = ToneOffsetsForBands(context.tone, eqBandFreqsHz);
    {
        auto postGain = runChain([&](hl2::wdsp::TxChannel& ch) {
            LoadEqualiser(ch, eqBandFreqsHz, std::vector<double>(eqBandFreqsHz.size(), 0.0));
        });
        auto stats = MeasureSamples(postGain, context.sampleRateHz, eqBandFreqsHz);
        const auto rawBandStats = MeasureSamples(rawMicSamples, context.sampleRateHz, eqBandFreqsHz);
        double rawBandAvgDb = 0.0;
        for (double db : rawBandStats.bandEnergyDb) rawBandAvgDb += db;
        if (!rawBandStats.bandEnergyDb.empty()) rawBandAvgDb /= static_cast<double>(rawBandStats.bandEnergyDb.size());
        if (!stats.bandEnergyDb.empty() && stats.bandEnergyDb.size() == current.eqBandGainsDb.size()) {
            double avgBandDb = 0.0;
            for (double db : stats.bandEnergyDb) avgBandDb += db;
            avgBandDb /= static_cast<double>(stats.bandEnergyDb.size());
            for (size_t i = 0; i < current.eqBandGainsDb.size(); i++) {
                double correction = -(stats.bandEnergyDb[i] - avgBandDb) * kEqCorrectionStrength;
                correction = std::clamp(correction, -kEqMaxCorrectionDb, kEqMaxCorrectionDb);
                if (eqBandFreqsHz[i] < kLowCutBelowHz) {
                    // Nothing useful for speech lives down here, and a weak band must never be boosted just to even things out: cut it,
                    // hard when the recording shows real rumble (thumps, hum, breath) - it only eats transmit power.
                    // Judged on the raw recording: the transmit filter later removes what lies below the passband, but the leveler, CFC
                    // and compressor ahead of it still react to it.
                    const bool rumble = rawBandStats.bandEnergyDb.size() == stats.bandEnergyDb.size() && rawBandStats.bandEnergyDb[i] - rawBandAvgDb > kRumbleAboveAverageDb;
                    out.rumbleDetected = out.rumbleDetected || rumble;
                    correction = rumble ? -kLowCutHardDb : -kLowCutSoftDb;
                }
                if (i < toneOffsets.size()) correction += toneOffsets[i];   // the operator's own tone choice, on top of the evening-out
                out.eqBandGainsDb[i] = std::clamp(current.eqBandGainsDb[i] + correction, kEqGainMinDb, kEqGainMaxDb);
            }
        } else {
            out.eqBandGainsDb = current.eqBandGainsDb;
            for (size_t i = 0; i < out.eqBandGainsDb.size() && i < toneOffsets.size(); ++i) {
                out.eqBandGainsDb[i] = std::clamp(out.eqBandGainsDb[i] + toneOffsets[i], kEqGainMinDb, kEqGainMaxDb);
            }
        }
    }

    // Stage 3: Leveler, measured on the REAL post-EQ audio (suggested EQ
    // now applied, Leveler/CFC/Compressor/ALC still neutral/off).
    out.speechLevelSpreadDb = ComputeSpeechLevelSpreadDb(rawMicSamples, context.sampleRateHz);
    out.suggestLevelerEnabled = out.speechLevelSpreadDb > kLevelerNeededSpreadDb;
    out.levelerDecayMs = kLevelerDecayMsDefault;
    {
        auto postEq = runChain([&](hl2::wdsp::TxChannel& ch) { LoadEqualiser(ch, eqBandFreqsHz, out.eqBandGainsDb); });
        auto stats = MeasureSamples(postEq, context.sampleRateHz, {});
        out.levelerTopDb = std::clamp(kLevelerTargetRmsDbfs - stats.rmsDbfs, kLevelerTopMinDb, kLevelerTopMaxDb);
    }

    // Stage 4: CFC, measured on the REAL post-Leveler audio (suggested EQ
    // + Leveler now applied, CFC/Compressor/ALC still neutral/off).
    {
        auto postLeveler = runChain([&](hl2::wdsp::TxChannel& ch) {
            LoadEqualiser(ch, eqBandFreqsHz, out.eqBandGainsDb);
            ch.SetLevelerEnabled(out.suggestLevelerEnabled);
            ch.SetLevelerTop(out.levelerTopDb);
            ch.SetLevelerDecay(out.levelerDecayMs);
        });
        auto stats = MeasureSamples(postLeveler, context.sampleRateHz, {});
        out.postLevelerCrestDb = stats.crestFactorDb;
        out.suggestCfcEnabled = stats.crestFactorDb > kCfcNeededCrestDb;
        double scale = std::clamp(1.0 + (stats.crestFactorDb - kCfcNominalCrestDb) * kCfcScalePerCrestDb, kCfcScaleMin, kCfcScaleMax);
        scale = std::clamp(scale * (1.0 + 0.2 * context.compressionBias), kCfcScaleMin, kCfcScaleMax);   // punchier or more relaxed, as asked
        out.cfcCompDb.resize(cfcDefaultCompDb.size());
        for (size_t i = 0; i < cfcDefaultCompDb.size(); i++) out.cfcCompDb[i] = cfcDefaultCompDb[i] * scale;
        out.cfcPostEqDb.resize(cfcDefaultPostEqDb.size());
        for (size_t i = 0; i < cfcDefaultPostEqDb.size(); i++) out.cfcPostEqDb[i] = cfcDefaultPostEqDb[i] * scale;
    }

    // Stage 5: Compressor, measured on the REAL post-CFC-and-real-TX-
    // bandwidth-filter audio (the primary bandpass filter, bp0, sits
    // between CFC and Compressor in WDSP's own real xtxa() order - see
    // this file's own header remarks - and has been configured with the
    // real selected bandwidth on every runChain call all along, so its
    // effect is already naturally present here without any extra step).
    {
        auto postCfc = runChain([&](hl2::wdsp::TxChannel& ch) {
            LoadEqualiser(ch, eqBandFreqsHz, out.eqBandGainsDb);
            ch.SetLevelerEnabled(out.suggestLevelerEnabled);
            ch.SetLevelerTop(out.levelerTopDb);
            ch.SetLevelerDecay(out.levelerDecayMs);
            LoadCfc(ch, out.suggestCfcEnabled, cfcFrequenciesHz, out.cfcCompDb, out.cfcPostEqDb);
        });
        auto stats = MeasureSamples(postCfc, context.sampleRateHz, {});
        out.suggestCompressorEnabled = stats.crestFactorDb > kCompressorEnableCrestDb - 2.0 * context.compressionBias;
        double suggestedCompGain = (stats.crestFactorDb - kCompressorBaselineCrestDb) * kCompressorCrestToGainDb * (1.0 + 0.3 * context.compressionBias);
        out.compressorGainDb = std::clamp(suggestedCompGain, 0.0, kCompressorGainCapDb);
    }

    // Stage 6: ALC, measured on the REAL post-Compressor-and-CESSB audio
    // (CESSB replicated at its current on/off state, not newly suggested
    // this pass - see this file's own header remarks).
    {
        auto postComp = runChain([&](hl2::wdsp::TxChannel& ch) {
            LoadEqualiser(ch, eqBandFreqsHz, out.eqBandGainsDb);
            ch.SetLevelerEnabled(out.suggestLevelerEnabled);
            ch.SetLevelerTop(out.levelerTopDb);
            ch.SetLevelerDecay(out.levelerDecayMs);
            LoadCfc(ch, out.suggestCfcEnabled, cfcFrequenciesHz, out.cfcCompDb, out.cfcPostEqDb);
            ch.SetCompressorEnabled(out.suggestCompressorEnabled);
            ch.SetCompressorGain(out.compressorGainDb);
        });
        auto stats = MeasureSamples(postComp, context.sampleRateHz, {});
        // In dB, as WDSP and the ALC control take it (2026-12-03: a plain ratio was passed here, about 4 dB where 12 were needed).
        out.alcMaxGainDb = std::clamp(kTargetPeakDbfs - stats.peakDbfs, kAlcMaxGainMinDb, kAlcMaxGainMaxDb);
    }

    if (context.wantPreview) {
        // One more pass with EVERYTHING suggested switched on together (including the noise gate and the ALC ceiling), for playback and
        // the before/after numbers. The background-noise recording goes through the same chain so the gate's effect shows.
        auto finalConfigure = [&](hl2::wdsp::TxChannel& ch) { LoadSuggestion(ch, out, eqBandFreqsHz, cfcFrequenciesHz); };
        // Noise reduction comes first in the real path (before the whole TX chain), so the preview does it first too.
        NoiseProfile nr;
        if (out.suggestNoiseReduction) nr.power = out.noiseProfilePower;
        const bool useNr = out.suggestNoiseReduction && nr.Valid();
        const std::vector<float> reduced = useNr ? ApplyNoiseReduction(rawMicSamples, nr, out.noiseReductionDepthDb) : std::vector<float>();
        out.previewAudio = runChainOn(useNr ? std::span<const float>(reduced) : rawMicSamples, finalConfigure);
        const auto after = MeasureSamples(out.previewAudio, context.sampleRateHz, {});
        out.rawPeakDbfs = rawStats.peakDbfs;
        out.rawRmsDbfs = rawStats.rmsDbfs;
        out.previewPeakDbfs = after.peakDbfs;
        out.previewBandEnergyDb = MeasureSamples(out.previewAudio, context.sampleRateHz, eqBandFreqsHz).bandEnergyDb;
        out.previewRmsDbfs = after.rmsDbfs;
        if (!noiseFloorSamples.empty()) {
            out.rawNoiseRmsDbfs = MeasureSamples(noiseFloorSamples, context.sampleRateHz, {}).rmsDbfs;
            const std::vector<float> noiseReduced = useNr ? ApplyNoiseReduction(noiseFloorSamples, nr, out.noiseReductionDepthDb) : std::vector<float>();
            const auto noiseAfter = runChainOn(useNr ? std::span<const float>(noiseReduced) : noiseFloorSamples, finalConfigure);
            out.previewNoiseRmsDbfs = MeasureSamples(noiseAfter, context.sampleRateHz, {}).rmsDbfs;
        }
        out.hasPreview = true;
    }

    return out;
}

} // namespace hl2::audio
