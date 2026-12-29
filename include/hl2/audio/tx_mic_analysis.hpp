#pragma once

#include <span>
#include <vector>

// TX Mic Wizard - 2026-09-01, user: "have the user speak into the mic say a
// few sentences analyse it for best settings then apply them." Pure,
// GUI-independent math (same "testable free functions" convention as this
// directory's other tx_* modules) - the app_hl2_gui layer owns recording the
// samples and presenting/applying the result; nothing here touches a live
// radio, QSettings, or the app's OWN live TxChannel instance (a private,
// scratch one is constructed internally for simulation only - see
// ComputeFullChainSuggestedTxSettings's own remarks).
//
// Deliberately does NOT attempt to measure transmitted RF quality (IMD,
// occupied bandwidth, splatter) the way the earlier, since-removed
// "Auto-Tune TX" feature tried to (see that feature's own project memory -
// it was pulled because its 2-tone test signal was measured downstream of
// itself and its drive-level sweep never actually varied the transmitted
// signal below 51% power, i.e. it was measuring noise, not signal). This
// module only ever characterizes the raw MIC INPUT the app already fully
// controls and can observe directly, and its own progressively-processed
// result through each REAL stage - a fundamentally more tractable problem,
// closer to a standard "auto level" wizard than an RF-linearity optimizer.
// See the project's standing rule - this module computes SUGGESTIONS
// only; the caller decides whether/what to apply, never silently
// overwrites a real setting on its own.
//
// REDESIGNED 2026-09-27 (user: "run through the different settings in
// order of the tx audio chain and then produce the best settings for them
// tests... make sure we are using the complete wdsp chain including the
// equaliser") - the original ComputeSuggestedTxSettings computed every
// suggestion independently from ONE set of stats measured on the single
// raw, untouched recording, which cannot account for how each stage
// changes the signal the NEXT stage actually sees (boost an EQ band and
// the crest factor the compressor suggestion was based on has already
// changed). ComputeFullChainSuggestedTxSettings replaces that: it drives
// a private, offline TxChannel (hl2::wdsp) through the REAL processing
// order confirmed directly in this project's own vendored
// third_party/wdsp/Source/TXA.c's own xtxa(), combined with how this
// app's own TxChannel::ProcessInto calls DEXP separately ahead of it:
// DEXP -> Mic Gain -> (Phase Rotator, not simulated - see its own remarks)
// -> Graphic EQ -> Leveler -> CFC -> the real selected TX bandwidth filter
// -> Compressor -> (CESSB, replicated at its current on/off state, not
// newly suggested) -> ALC. Each stage is measured on the REAL post-
// previous-stage audio (TxChannel::Process's own `out.I` - confirmed
// genuine real-valued, listenable audio at every point in this chain, not
// modulated RF, by this app's own pre-existing TX Monitor feature which
// plays `out.I` straight to the speaker) before its own
// suggestion is computed, then that suggestion is applied before moving
// to the next stage - so every later suggestion reflects what the
// operator's real chain will actually feed it, not a raw-signal guess.
// TX Mic Wizard, ROUND 2 (2026-09-27, user: "optimising for the microphone
// audio level with prompts to turn it up or down... a background noise
// test should be run which should then provide the needed information for
// a noise gate... the profiles for different bandwidths should... have
// their own tests... one after the other") - three additions layered onto
// the design above:
//
// 1. A live mic-level check BEFORE the main recording - AssessMicLevel is
// the pure classifier (too quiet/good/too hot) the app_hl2_gui layer polls
// against a rolling live level while the operator adjusts their input and
// watches a real-time meter, so a badly-clipping or barely-there raw
// signal never reaches the main recording at all (no amount of downstream
// digital Mic Gain fixes a raw analog/OS input level that's already
// wrong).
//
// 2. Adaptive recording length - ShouldExtendRecording/
// ComputeActiveSpeechRatio let the app_hl2_gui layer keep recording past
// the old fixed 6s (up to a caller-chosen cap) when the recording so far
// is mostly pauses rather than real speech, so a quiet talker or one with
// long natural pauses still ends up with enough genuine speech content to
// measure confidently, instead of a short recording that's accidentally
// mostly silence.
//
// 3. A background noise-floor test informs a REAL suggestion for DEXP
// ("vox-dexp" in WDSP's own terms - a genuine noise-gate/downward-
// expander already built into this app's own vendored WDSP 2.10, see
// TxChannel::SetDexpAttackThreshold's own remarks) - previously DEXP was
// only ever REPLICATED at its current on/off state while measuring later
// stages, never itself suggested (deferred as "a separate, harder problem"
// in this file's own original remarks above). ComputeFullChainSuggestedTxSettings
// now takes an optional separate noiseFloorSamples buffer (silence/room-
// tone only, captured before the operator speaks) and, when supplied,
// suggests a real DEXP enable/threshold from it - deliberately NOT
// touching voice-finishing chain's own, separate Noise Gate implementation
// (tx_noise_gate.cpp) - unifying those two is its own separate, later
// task, not this one.
namespace hl2::audio {

// Live mic-level guidance, 2026-09-27 - see this file's own "ROUND 2"
// remarks above. Deliberately just 3 states with simple, named-constant
// thresholds (not a continuous 0-100 "quality score") - the operator only
// ever needs one of three actions: turn it up, turn it down, or stop
// touching it and click Continue.
enum class MicLevelAssessment { TooQuiet, Good, TooHot };

// The two mic peak levels the TX Mic Wizard works to (dBFS): the level it sets the microphone gain for ("recommended": the loudest peaks land here), and the level above which it calls the
// microphone too hot. The TX microphone meter shows the first as a marker and glows when a peak goes over either (2026-11-22). One definition, used by the analysis and the meter.
inline constexpr double kWizardRecommendedPeakDbfs = -6.0;
inline constexpr double kWizardTooHotPeakDbfs = -3.0;

[[nodiscard]] MicLevelAssessment AssessMicLevel(double peakDbfs);

// Fraction of samples whose magnitude is at least kActiveSpeechThresholdFactor
// (see the .cpp) times the recording's own peak - a simple, cheap "how much
// of this is real speech vs. pause/breath" proxy, not a true voice-activity
// detector (no spectral/cadence modeling) - deliberately simple, matching
// this module's own "conservative first-cut heuristic" posture throughout.
[[nodiscard]] double ComputeActiveSpeechRatio(std::span<const float> samples);

// True if the recording captured SO FAR doesn't yet have enough real
// speech content to measure confidently (ComputeActiveSpeechRatio below
// its own target) AND recording longer is still allowed (samplesSoFar's
// own duration hasn't reached maxSeconds yet). The app_hl2_gui layer polls
// this periodically while recording continues past the old fixed minimum,
// stopping the moment either condition flips.
/// How much the level of your speech varies, in dB (2026-10-09): the recording is cut into 50 ms slices, the quiet gaps are ignored, and this is
/// the gap between the loud end and the soft end of the rest (the 90th and 10th percentile). A steady talker is around 4-6 dB, someone who
/// leans toward and away from the microphone or whispers and shouts is 10 dB or more. 0 when there is too little speech to judge.
[[nodiscard]] double ComputeSpeechLevelSpreadDb(std::span<const float> samples, double sampleRateHz);

/// Voice tone preference (2026-10-09): how much more (or less) bass, middle and treble the operator wants, in dB (about -6 to +6 each).
struct ToneChoice {
    double lowDb = 0.0;
    double midDb = 0.0;
    double highDb = 0.0;
    [[nodiscard]] bool IsFlat() const { return lowDb == 0.0 && midDb == 0.0 && highDb == 0.0; }
};

/// The tone choice as an extra gain for each equaliser band: bass below about 300 Hz, middle from about 700 Hz to 2.5 kHz, treble from about
/// 3.5 kHz up, blending smoothly (in log frequency) in between.
[[nodiscard]] std::vector<double> ToneOffsetsForBands(const ToneChoice& tone, const std::vector<double>& bandFreqsHz);

[[nodiscard]] bool ShouldExtendRecording(std::span<const float> samplesSoFar, double sampleRateHz, double maxSeconds);

struct TxMicAnalysisResult {
    double peakDbfs = -100.0;
    double rmsDbfs = -100.0;
    double crestFactorDb = 0.0; // peakDbfs - rmsDbfs; how far loud syllables sit above the average level
    std::vector<double> bandEnergyDb; // one entry per requested band frequency, RMS energy in that band (dB, not calibrated to dBFS - only relative comparisons between bands are meaningful)
};

// Real, live TX chain values, used as the baseline for suggestions that
// are inherently relative (Compressor/ALC/EQ - see ComputeSuggestedTxSettings'
// own remarks). micGainDb is NOT one of those - the recording itself is
// always raw/ungained (captured pre-DSP, see AnalyzeMicSamples's own
// remarks), so the suggested mic gain is computed as an absolute value
// straight from analysis.peakDbfs, independent of current.micGainDb. Kept
// here anyway so the caller can show a Current-vs-Suggested comparison.
// eqBandFreqsHz mirrors radio_constants.hpp's kTxEqFrequenciesHz/
// kRxEqFrequenciesHz (passed in by the caller rather than duplicated here,
// since this module has no dependency on the GUI app layer).
struct TxMicCurrentSettings {
    double micGainDb = 13.0;
    bool compressorEnabled = false;
    double compressorGainDb = 5.0;
    double alcMaxGainDb = 3.0;
    std::vector<double> eqBandGainsDb; // current per-band values, same order/length as the eqBandFreqsHz passed to AnalyzeMicSamples

    // Added for ComputeFullChainSuggestedTxSettings, 2026-09-27 - Leveler
    // and CFC now get real suggestions too (see this file's own top
    // remarks), so their current state joins the Current-vs-Suggested
    // comparison the same way Compressor/ALC/EQ already did.
    bool levelerEnabled = false;
    double levelerTopDb = 0.0;
    int levelerDecayMs = 250;
    bool cfcEnabled = false;

    // Added 2026-09-27 (audit finding: without these, a guard-trip fallback
    // in ComputeFullChainSuggestedTxSettings had nothing of the operator's
    // OWN curve to fall back to and silently substituted the generic
    // reference default curve instead - the one field that broke this
    // module's own "leave untouched, never guess" invariant. Empty means
    // "caller didn't supply it" (e.g. existing unit tests, or a future
    // caller with no CFC UI) - the fallback in that case still uses the
    // reference default, same behavior as before this fix.
    std::vector<double> cfcCompDb;
    std::vector<double> cfcPostEqDb;

    // Added 2026-09-27 ("ROUND 2" - see this file's own top remarks) - the
    // operator's real current DEXP state, for the same Current-vs-
    // Suggested comparison every other stage already gets. Real WDSP
    // construction default threshold (0.050), matching
    // TxMicChainContext's own dexpAttackThreshold default.
    bool dexpEnabled = false;
    double dexpAttackThreshold = 0.050;
};

struct TxMicSuggestedSettings {
    double micGainDb = 13.0;
    bool suggestCompressorEnabled = false;
    double compressorGainDb = 5.0;
    double alcMaxGainDb = 3.0;
    std::vector<double> eqBandGainsDb; // absolute suggested values, same order/length as current.eqBandGainsDb

    // Leveler - suggested 2026-09-27. topDb is WDSP's own real AGC ceiling
    // (SetLevelerTop) computed so the post-EQ signal's own measured peak
    // settles near the target headroom used everywhere else in this
    // module; decayMs is a fixed, conservative speech-appropriate value
    // (not derived from the recording - WDSP's own real construction
    // default already suits ordinary speech cadence, and deriving a
    // per-recording decay from a short sample risks tuning to that one
    // sample's own pause lengths rather than speech in general).
    bool suggestLevelerEnabled = true;
    double levelerTopDb = 0.0;
    int levelerDecayMs = 250;

    // CFC - suggested 2026-09-27. Keeps the reference-matched default
    // curve's own SHAPE (kCfcDefaultFrequenciesHz/CompDb/PostEqDb - a
    // proven, hardware-verified starting point) and only suggests a
    // single overall scale factor applied uniformly to the default
    // comp/post-EQ depths, derived from the recording's own measured
    // dynamics post-Leveler - deliberately NOT a from-scratch per-node
    // curve redesign (see this file's own top remarks on why: CFC's real
    // control surface is a full 10-node table, and auto-deriving a novel
    // frequency-dependent companding shape from one short speech sample
    // is a fundamentally harder, higher-risk problem than scaling an
    // already-proven shape). compDb/postEqDb are the actual resulting
    // per-node values the caller should push, already scaled - not the
    // raw scale factor itself, so the caller never has to know the
    // default curve's own numbers to apply this.
    bool suggestCfcEnabled = true;
    std::vector<double> cfcCompDb;   // same length/order as radio_constants.hpp's kCfcDefaultCompDb
    std::vector<double> cfcPostEqDb; // same length/order as radio_constants.hpp's kCfcDefaultPostEqDb

    // DEXP - suggested 2026-09-27 ("ROUND 2", see this file's own top
    // remarks) from a SEPARATE background noise-floor recording (silence/
    // room-tone only), not the main speech recording - threshold is set a
    // fixed margin above the measured noise floor's own average level, so
    // ordinary room noise stays gated out while real speech (typically
    // much louder) opens it. Falls back to current.dexpEnabled/
    // dexpAttackThreshold unchanged when no noise-floor recording is
    // supplied (same "never guess" posture as every other stage).
    bool suggestDexpEnabled = false;
    double dexpAttackThreshold = 0.050;

    // Noise floor's own per-band spectral profile, 2026-09-27 (user,
    // asked directly: "would having the room noise level measurements
    // allow noise cancelling in the transmit audio?" - answer: not by
    // itself, a plain RMS/peak level only supports a GATE threshold
    // (above); real noise CANCELLATION needs to know which frequencies
    // the noise actually lives at. User: "yes go ahead" to capturing
    // that now while already recording the silence, ready for whenever a
    // real TX noise-reduction stage gets built - nothing in this app
    // consumes this yet, it is captured and stored ONLY). Same
    // eqBandFreqsHz bands/order as eqBandGainsDb - empty when
    // noiseFloorSamples wasn't supplied.
    std::vector<double> noiseFloorBandEnergyDb;

    // Noise reduction (2026-10-09): taking the room noise out of the voice itself, from the background-noise recording (see
    // tx_noise_reducer.hpp). noiseProfilePower is the learned profile (empty when there was no usable noise recording).
    bool suggestNoiseReduction = false;
    ToneChoice tone;   // the tone choice this suggestion was made with (echoed back for the explanation)
    double compressionBias = 0.0;   // likewise
    // De-esser (2026-10-09): harsh "s" sounds measured in the recording. sibilanceExcessDb is how far the loud 5-8 kHz bursts sit above the
    // typical voiced level (about -10 or lower is natural, above -5 sounds harsh); the suggested threshold is where the de-esser starts working.
    bool suggestDeEsser = false;
    double deEsserThresholdDb = -24.0;
    double sibilanceExcessDb = -100.0;
    bool rumbleDetected = false;    // clear energy below 100 Hz in the recording (desk thumps, mains hum, breath): cut hard
    std::vector<double> previewBandEnergyDb;   // band levels of the processed preview (same bands as the raw analysis), for the before/after graph

    // Why the leveler and CFC were suggested on or off (2026-10-09): they are only suggested when the recording shows they would help.
    double speechLevelSpreadDb = 0.0;   // see ComputeSpeechLevelSpreadDb
    double postLevelerCrestDb = 0.0;    // peak-to-average of the recording after the equaliser and leveler
    double noiseReductionDepthDb = 12.0;
    std::vector<float> noiseProfilePower;

    // Preview of the whole suggestion (2026-10-09), only filled in when TxMicChainContext::wantPreview is set: the recording run through
    // the full chain with every suggested setting applied, plus its measured levels, so the wizard can play it back and show a
    // before/after. The "before" numbers are the raw recording's own.
    bool hasPreview = false;
    std::vector<float> previewAudio;     // processed recording, same sample rate as the input
    double rawPeakDbfs = -100.0;
    double rawRmsDbfs = -100.0;
    double rawNoiseRmsDbfs = -100.0;     // the background-noise recording (-100 if none was supplied)
    double previewPeakDbfs = -100.0;
    double previewRmsDbfs = -100.0;
    double previewNoiseRmsDbfs = -100.0; // the background noise after the same chain (so the gate's effect shows)
};

// Analyzes a buffer of raw, PRE-DSP mic samples (mono, nominal [-1,1]
// range, same convention the mic-capture callback's own chunks already
// use). eqBandFreqsHz drives per-band energy measurement via a constant-Q
// bandpass (hl2::audio::Biquad + MakeBandpass, this directory's own shared
// filter building block - same one TxParametricEq/TxDeEsser/
// TxMultibandCompressor already use) centered at each frequency.
[[nodiscard]] TxMicAnalysisResult AnalyzeMicSamples(std::span<const float> samples, double sampleRateHz,
                                                      const std::vector<double>& eqBandFreqsHz);

// Turns a measured analysis into suggested absolute TX chain values.
// Conservative by design (capped correction magnitudes, named constants) -
// this is a first-cut heuristic, not an authoritative reference the way
// the app's real reference-matched defaults are, so it should never claim
// more confidence than that.
//
// SUPERSEDED 2026-09-27 by ComputeFullChainSuggestedTxSettings for real
// use (see this file's own top remarks) - kept only because it is still
// the simpler, WDSP-independent fallback this module's own unit tests use
// to lock the underlying per-stage formulas (mic gain from peak, EQ from
// relative band energy) independently of the full chain-simulation
// plumbing. Not called by the app's own real TX Mic Wizard flow anymore.
[[nodiscard]] TxMicSuggestedSettings ComputeSuggestedTxSettings(const TxMicAnalysisResult& analysis,
                                                                  const TxMicCurrentSettings& current);

// Everything ComputeFullChainSuggestedTxSettings needs about the REAL
// chain state it isn't itself suggesting - the stages it must faithfully
// replicate while measuring and suggesting the others. sampleRateHz/
// bufferSize configure the private scratch TxChannel this constructs
// internally (bufferSize is an implementation-detail processing block
// size for the offline simulation, unrelated to the app's own real
// TxBufferSize - any value TxChannel accepts works; the caller does not
// need to match its own live constant). txFilterLowHz/txFilterHighHz are
// the REAL edges for the operator's currently-selected TX mode/bandwidth
// (radio_constants.hpp's own ComputeTxFilterEdges, computed by the
// caller so this module stays independent of hl2::wdsp::TxMode). DEXP and
// CESSB are replicated at their real current settings (not newly
// suggested this pass - see this file's own top remarks on Phase Rotator
// for the same reasoning: correctly simulating them matters for what the
// LATER stages see, but auto-tuning them is a separate, harder problem
// deferred for now).
struct TxMicChainContext {
    double sampleRateHz = 48000.0;
    int bufferSize = 1024;
    double txFilterLowHz = 70.0;
    double txFilterHighHz = 3980.0;

    // Added 2026-09-27 (audit finding: the scratch channel was never told
    // the operator's real TX mode at all, silently left at WDSP's own
    // construction default regardless of AM/FM/CW/etc. being selected).
    // Same numeric-int treatment as txFilterLowHz/HighHz above, for the
    // same reason - this module stays independent of hl2::wdsp::TxMode's
    // own header; the value is WDSP's own real `txaMode` enum ordinal
    // (hl2::wdsp::TxMode's numeric values, wdsp_tx_channel.hpp - Usb = 1
    // is the default here since ordinary speech mic setup is USB far more
    // often than any other mode). The caller casts its own real mode enum
    // straight to int; this module casts it straight back before calling
    // TxChannel::SetMode.
    int txModeValue = 1;

    bool dexpEnabled = false;
    double dexpDetectorTauMs = 20.0;
    double dexpAttackMs = 2.0;
    double dexpReleaseMs = 266.0;
    double dexpHoldMs = 500.0;
    double dexpExpansionRatio = 3.1623;
    double dexpHysteresisRatio = 0.7943;
    double dexpAttackThreshold = 0.0794;

    bool cessbEnabled = false;

    // How hard to compress (2026-10-09): -1 (rag-chew) .. 0 (natural) .. +1 (contest / DX). Moves the compressor and CFC
    // strength and how readily they switch on.
    double compressionBias = 0.0;
    ToneChoice tone;            // extra bass / mid / treble the operator asked for, added on top of the evened-out tone
    bool wantPreview = false;   // also produce TxMicSuggestedSettings::previewAudio and the before/after levels (one more pass over the recording)
};

// The real, chain-ordered replacement for ComputeSuggestedTxSettings -
// see this file's own top remarks for the full design and real processing
// order this follows. Returns current's own values unchanged for any
// stage the simulation itself could not run (e.g. an empty recording),
// same "never guess" posture as the rest of this module. noiseFloorSamples
// is a SEPARATE, short silence/room-tone recording (see this file's own
// "ROUND 2" remarks) - empty skips the DEXP suggestion entirely, falling
// back to current.dexpEnabled/dexpAttackThreshold unchanged.
[[nodiscard]] TxMicSuggestedSettings ComputeFullChainSuggestedTxSettings(
    std::span<const float> rawMicSamples, const TxMicChainContext& context, const TxMicCurrentSettings& current,
    const std::vector<double>& eqBandFreqsHz, const std::vector<double>& cfcFrequenciesHz,
    const std::vector<double>& cfcDefaultCompDb, const std::vector<double>& cfcDefaultPostEqDb,
    std::span<const float> noiseFloorSamples = {});

/// A recording run through the transmit chain with every suggested setting applied (what the wizard's playback uses). Feed it what the chain
/// gets on air: the microphone after noise reduction and voice finishing. Empty if the arguments do not fit. Uses the same private scratch
/// channel as the function above, so never call the two at once.
[[nodiscard]] std::vector<float> RenderThroughSuggestedChain(std::span<const float> input, const TxMicChainContext& context,
                                                             const TxMicSuggestedSettings& suggested, const std::vector<double>& eqBandFreqsHz,
                                                             const std::vector<double>& cfcFrequenciesHz);

} // namespace hl2::audio
