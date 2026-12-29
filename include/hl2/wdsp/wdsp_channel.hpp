#pragma once

#include <atomic>
#include <optional>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// This calls WDSP's real C functions directly - the DSP engine
// is compiled straight into this project (see third_party/wdsp), so
// there's no interop/marshaling boundary at all, just a normal function
// call. See docs/architecture.md for why WDSP itself isn't reimplemented.
namespace hl2::wdsp {

/// Demodulation mode for an RXA (receive) channel. Values match WDSP's own
/// `enum rxaMode` in RXA.h exactly - passed straight through as an int.
enum class RxMode : int {
    Lsb = 0,
    Usb = 1,
    Dsb = 2,
    CwL = 3,
    CwU = 4,
    Fm = 5,
    Am = 6,
    DigU = 7,
    Spec = 8,
    DigL = 9,
    Sam = 10,
    Drm = 11,
    Wbfm = 12,
};

/// Metering point for RxChannel::GetMeter. Values match WDSP's own
/// `enum rxaMeterType` in RXA.h exactly. SAv is the genuine S-meter tap -
/// independently confirmed 2026-08-23 directly in `RXA.c`'s own `xrxa()`
/// (the real per-block call order): `xmeter(smeter)` fires right after
/// `xnbp(nbp0)` (the noise-blanker bandpass, kept in sync with the real
/// user-selected filter width via `RXASetPassband` - see
/// SetRXABandpassFreqs's own remarks) and well before `xwcpagc` (AGC) and
/// the final `xbandpass(bp1)` demod filter - i.e. genuinely post-filter,
/// pre-AGC/demod, matching this member's own name.
enum class RxaMeterType : int {
    SPk = 0,
    SAv = 1,
    AdcPk = 2,
    AdcAv = 3,
    AgcGain = 4,
    AgcPk = 5,
    AgcAv = 6,
};

/// AGC speed/mode - values match WDSP's own `SetRXAAGCMode` switch exactly
/// (third_party/wdsp/Source/wcpAGC.c). WDSP applies a different
/// internal hang-time/decay preset per mode (`loadWcpAGC`), not exposed as
/// separate settable fields here - a deliberate "trust WDSP's own per-mode
/// presets" scope rather than exposing the
/// full manual tau/hang surface. Custom (5, WDSP's own default/fallback)
/// is deliberately not exposed for the same reason:
/// WDSP doesn't set meaningful hang/decay for it on
/// its own.
enum class AgcMode : int {
    Off = 0,
    Long = 1,
    Slow = 2,
    Medium = 3,
    Fast = 4,
    Custom = 5,
};

/// One decoded I/Q sample buffer pair processed through a channel.
/// The CW peaking filter's types, numbered as WDSP's SetRXASPCWSelection takes them.
enum class CwPeakFilterType : int { DoublePole = 0, Matched = 1, Gaussian = 2, BiQuad = 3 };

/// Where the AGC is working, as levels of the signal going into the receiver (dB, 0 = full scale).
struct AgcLevels {
    double kneeDb = 0.0;   // above this the AGC holds the audio level steady; below it the gain is at its most
    double hangDb = 0.0;   // above this the AGC's hang time applies (the modes that hang)
};

struct IqBuffers {
    std::vector<float> I;
    std::vector<float> Q;
};

/// Imports cached FFTW "wisdom" (empirically-measured optimal transform
/// plans) from `directory` if present, or computes and exports it there if
/// not - directory must end in a path separator (WDSP's own wisdom.c does
/// a raw strcat, no separator added). Real gap found previously (this
/// caching step was never called): without this, EVERY FFTW_PATIENT-planned
/// transform anywhere in WDSP (e.g. the bandpass filter every RxChannel
/// implicitly creates) pays a full, uncached empirical measurement cost
/// the FIRST time that exact size is ever requested in a PROCESS's
/// lifetime - measured here at 55-75 seconds per fresh process (each of
/// this project's own ctest-spawned test processes paid it independently).
/// Calling this once, early, with a persistent on-disk directory makes
/// every subsequent process instant instead. Safe to call more than once
/// per process (WDSP's own import-or-compute-then-export logic is
/// idempotent) - RxChannel's constructor does NOT call this automatically
/// (a library shouldn't silently write cache files without the caller
/// choosing where) - call it once, early, in whatever eventually becomes
/// this project's own app entry point / test-suite global setup.
void LoadOrCreateWisdom(const std::string& directory);

/// WDSP's filter cache: a filter already worked out is copied instead of calculated again. Switches it on and loads what was saved in
/// `directory` (none, or a damaged file, just starts empty). Call once at start-up, before any channel; SaveFilterCache() at exit.
void StartFilterCache(const std::string& directory);
void SaveFilterCache();

/// A neural noise reduction model file to use instead of the built-in one (slot 0 = Standard, 1 = Premium); empty goes back to
/// the built-in. Used by receivers made after the call. A file WDSP cannot read leaves the built-in model in place.
void SetNeuralNoiseReductionModelFile(int slot, const std::string& path);

/// Whether LoadOrCreateWisdom already has its saved file in `directory`; without it the call takes a good while.
[[nodiscard]] bool WisdomSaved(const std::string& directory);

/// What WDSP says it is working on while it makes that file (empty at other times is possible).
[[nodiscard]] std::string WisdomStatus();

/// A safe RAII wrapper around one WDSP RXA (receive) channel. Opens on
/// construction, closes on destruction (a leaked/re-opened channel index
/// risks real corruption, not just a resource leak).
class RxChannel {
public:
    /// Makes every RxChannel constructed AFTER this call wait for WDSP's DSP thread to finish each block (WDSP's "block for
    /// output" mode) instead of returning whatever is ready. Off by default. The program turns it on for USB receivers, whose
    /// bursts of samples otherwise break up the audio. Tests use it too: without it Process() returns silence whenever the DSP thread has not been scheduled yet, which on a loaded
    /// machine (tests running in parallel) made output-dependent tests fail at random.
    static void SetBlockForOutputDefault(bool block);
    [[nodiscard]] static bool BlockForOutputDefault();

    /// channel: index, must be unique across every open channel in the
    /// process. sampleRate: input/DSP/output rate in Hz (same value for
    /// all three). bufferSize: samples, for both input and DSP
    /// processing/output. Equivalent to the 4-arg constructor below with
    /// wireSampleRate == audioSampleRate == sampleRate (the symmetric
    /// case every caller used before 2026-08-04's wire/audio rate split -
    /// kept as the simple default so every existing call site/test stays
    /// unchanged).
    RxChannel(int channel, int sampleRate, int bufferSize);

    /// 2026-08-04 - wireSampleRate (the raw I/Q rate arriving from the
    /// radio) may genuinely differ from audioSampleRate (the internal
    /// DSP/demod/output rate) - a known-good reference configuration runs
    /// the wire at 192000Hz specifically to widen the spectrum/waterfall's available
    /// bandwidth while keeping actual audio demod at 48000Hz (see
    /// MainWindow::RxWireSampleRate's own remarks for the full real-world
    /// reasoning). WDSP's own built-in ratio-based resampler
    /// (third_party/wdsp/Source/channel.c's `pre_main_build`, confirmed
    /// via direct source read - NOT reimplemented here) transparently
    /// decimates wireSampleRate down to audioSampleRate; this class just
    /// passes both real rates through to WDSP's own OpenChannel.
    /// wireBufferSize: raw input samples per Process() call, at
    /// wireSampleRate - see Process()'s own remarks for the OUTPUT size
    /// this implies (asymmetric when the two rates differ).
    RxChannel(int channel, int wireSampleRate, int audioSampleRate, int wireBufferSize);
    ~RxChannel();

    RxChannel(const RxChannel&) = delete;
    RxChannel& operator=(const RxChannel&) = delete;
    RxChannel(RxChannel&&) = delete;
    RxChannel& operator=(RxChannel&&) = delete;

    /// Sets the demodulation mode. WDSP's SetRXAMode no-ops if the
    /// requested mode already
    /// equals the channel's current internal mode (a real bug once found
    /// in an earlier implementation) - this class primes with a non-default mode at
    /// construction so the first real SetMode call is always a genuine
    /// transition, same discipline preserved here.
    void SetMode(RxMode mode);

    /// Sets the demod passband's low/high edges in Hz, relative to the
    /// channel's center frequency (negative values are valid and normal -
    /// e.g. LSB's passband sits entirely below center; this is WDSP's own
    /// real native sign convention, confirmed directly from RXA.c's own
    /// create_rxa: nbp0 AND bp1 are both constructed with the IDENTICAL
    /// default edges, -4150.0/-150.0 Hz, matching LSB - the mode a fresh
    /// channel always starts in - proving they share ONE convention, not
    /// opposite ones). Call AFTER SetMode when both change together. Wraps
    /// WDSP's own real "Collectives" convenience function, RXASetPassband
    /// (RXA.c) - which itself calls SetRXABandpassFreqs ("bp1"),
    /// SetRXASNBAOutputBandwidth (SNB), and RXANBPSetFreqs ("nbp0", the
    /// primary filter that's actually always active - bp1 alone has ZERO
    /// audible effect for plain SSB/CW, since WDSP's own RXAbp1Check
    /// leaves it at run=0 unless AM/ANR/ANF/EMNR is active) all with the
    /// SAME unnegated (lowHz, highHz) - called directly rather than
    /// reimplemented, so there's no risk of drifting from that real
    /// relationship (a REAL bug, since fixed 2026-08-16: an earlier
    /// version of this method negated+swapped the nbp0 call specifically,
    /// based on an external, unverified claim - the construction-time
    /// evidence above is what actually settled it).
    void SetFilterBandwidth(double lowHz, double highHz);

    /// IF/passband shift, in Hz - moves what you hear without retuning the
    /// radio (a standard "IF SHIFT"/"passband tuning" control), runs
    /// FIRST in the RXA chain (shift.c's xshift, before resample/nbp0/
    /// demod) - a rotating complex exponential multiply, WDSP's own
    /// standard shift-without-retuning technique. Passed straight through
    /// to SetRXAShiftFreq, no sign inversion applied - whether a positive
    /// shiftHz moves the demodulated pitch up or down is NOT something
    /// shift.c's own math answers (that depends on this project's own
    /// full I/Q chain, a hardware/audio question, not a static-source
    /// one) - genuinely unverified in either direction, not guessed.
    void SetIfShift(double shiftHz);

    /// MNF (Manual/fixed Notch Filter) - a genuinely separate feature from
    /// ANF (SetNotchFilterEnabled, adaptive/automatic) - up to 1024
    /// user-placed notches (nbp.c's own "fnf" notch database,
    /// create_notchdb's maxnotches), independent of ANF and combinable
    /// with it (nbp.c, WDSP). Adds a notch at `index` (append: pass
    /// the current count) - `fcenterHz` MUST be the notch's real absolute
    /// RF frequency (e.g. 14074500.0), not an offset - see
    /// SetNotchTuneFrequency's own remarks for why. `active` always true -
    /// this class never exposes a per-notch disable, only whole-list
    /// add/delete.
    void AddNotch(int index, double fcenterHz, double fwidthHz);

    /// Moves/resizes the existing notch at `index` in place (RXANBPEditNotch) - what dragging a notch on the
    /// spectrum uses, so the audio never sees the notch removed and re-added mid-drag.
    void EditNotch(int index, double fcenterHz, double fwidthHz);

    /// Removes the notch at `index`, shifting every later notch down one -
    /// the caller's own list must be kept in the same order/index space.
    void DeleteNotch(int index);

    /// MNF master run - off leaves every notch entry intact, just not
    /// applied (distinct from ANF's own SetNotchFilterEnabled).
    void SetNotchesEnabled(bool enabled);

    /// Widens a notch beyond its configured width if it's narrower than
    /// the filter's own minimum resolvable width - re-verified 2026-08-16
    /// by reading `nbp.c`'s own `min_notch_width` directly (a real,
    /// mathematical FIR-resolution limit computed from tap count, sample
    /// rate, and window type - `RXANBPSetAutoIncrease` feeds this flag
    /// into that computation). No specific dB figure is stated anywhere
    /// in the vendored source - an earlier version of this comment
    /// claimed "~100dB attenuation", which wasn't traceable to anything
    /// in `nbp.c` and has been removed rather than left unverified.
    void SetNotchAutoIncrease(bool enabled);

    /// MNF notch positions are stored as absolute RF frequencies, but
    /// applied against the receiver's own baseband passband - confirmed by
    /// directly reading nbp.c's own calc_nbp_impulse: it computes
    /// offset = tunefreq + shift, clips notches against the passband at
    /// that offset, then subtracts it back out before building the real
    /// FIR impulse. This MUST be kept in sync with the receiver's own
    /// current VFO frequency (call on every retune) or every notch
    /// silently drifts off-target as you tune. Plain Hz, unnegated -
    /// directly wraps RXANBPSetTuneFrequency.
    void SetNotchTuneFrequency(double hz);

    /// MNF - IF/passband shift's own contribution to the same
    /// absolute-frequency space as SetNotchTuneFrequency above (see that
    /// method's own remarks on the real offset = tunefreq + shift
    /// formula, read directly from nbp.c's calc_nbp_impulse). Passed
    /// straight through to RXANBPSetShiftFrequency, no sign inversion -
    /// same "genuinely unverified, not guessed" honesty as SetIfShift's
    /// own remarks; callers should keep this fed the SAME raw value
    /// SetIfShift receives so both stay consistent with each other even
    /// if the true sign turns out to need flipping later.
    void SetNotchShiftFrequency(double hz);

    /// NB1 ("ANB" in WDSP source - classic hard/soft time-domain impulse
    /// blanker) on/off. Genuinely separate module from SNB
    /// (SetSpectralNoiseBlankerEnabled, frequency-domain) and NR1/NR2 - can
    /// run alongside either. Confirmed by direct reading of this project's
    /// own vendored nob.c/RXA.c: NEITHER classic blanker (NB1/NB2) is
    /// instantiated inside the RXA per-channel struct at all (zero anb/nob
    /// references anywhere in RXA.c/RXA.h) - both live behind a completely
    /// separate "EXT" id-table interface instead (panb[32]/pnob[32],
    /// nob.c/nobII.c), applied to the RAW wire-rate I/Q BEFORE fexchange2
    /// sees it - real impulse noise blanking has to happen ahead of any
    /// filtering or it gets smeared across the passband. Process() applies
    /// both internally (using this channel's own index as the EXT id,
    /// safe up to nob.c/nobII.c's own real MAX_EXT_ANBS/MAX_EXT_NOBS=32
    /// caps) so callers never need a second call site to remember.
    void SetNoiseBlanker1Enabled(bool enabled);

    /// NB2 ("NOB" in WDSP source - a second, independently-tunable
    /// time-domain blanker, mode 0/"zero" hard-blanking here) on/off - see
    /// SetNoiseBlanker1Enabled's own remarks for the shared real mechanism.
    /// Distinct id-table from NB1 (pnob[] vs panb[]) - both can run
    /// together on the same channel.
    void SetNoiseBlanker2Enabled(bool enabled);

    /// NB1 threshold - a multiplier of the running-average signal
    /// magnitude (nob.h's own real field comment: "triggers if (noise >
    /// threshold * average_signal_magnitude)"), not an absolute amplitude.
    void SetNoiseBlanker1Threshold(double threshold);

    /// NB2 threshold - same real multiplier-of-average-magnitude
    /// convention as NB1's own SetNoiseBlanker1Threshold.
    void SetNoiseBlanker2Threshold(double threshold);

    /// NB1 transition time, seconds (signal<->zero ramp) - WDSP's own
    /// `SetEXTANBTau`. Kept well under nob.c's own real hard MAX_TAU cap
    /// (0.002s, confirmed by direct source read) - a larger value would
    /// write past the end of WDSP's own fixed-size internal delay-line
    /// buffer, not just "work less well".
    void SetNoiseBlanker1Tau(double tauSeconds);
    /// NB1 hang time, seconds (time to stay at zero after noise clears) -
    /// WDSP's own `SetEXTANBHangtime`. Same MAX_HANG_TIME=0.002s real cap
    /// as SetNoiseBlanker1Tau's own remarks.
    void SetNoiseBlanker1Hangtime(double hangtimeSeconds);
    /// NB1 advance time, seconds (deadtime held BEFORE detected noise,
    /// i.e. how far ahead of the actual impulse the blanker pre-emptively
    /// zeroes) - WDSP's own `SetEXTANBAdvtime`. Same MAX_ADVTIME=0.002s
    /// real cap as SetNoiseBlanker1Tau's own remarks.
    void SetNoiseBlanker1Advtime(double advtimeSeconds);
    /// NB1 backtau, seconds - the time constant used in averaging the
    /// input signal's own magnitude (the "average_signal_magnitude" that
    /// SetNoiseBlanker1Threshold's multiplier compares against) - WDSP's
    /// own `SetEXTANBBacktau`. Unlike Tau/Hangtime/Advtime this is NOT
    /// bound by the same hard buffer-size cap (it only feeds an IIR
    /// averaging coefficient, no delay-line sizing involved).
    void SetNoiseBlanker1Backtau(double backtauSeconds);

    /// NB2 transition time, seconds - WDSP's own `SetEXTNOBTau` (nobII.c's
    /// own real setter name, despite the matching create_nobEXT
    /// constructor parameter being called "slewtime" - confirmed by direct
    /// source read of nobII.c, not assumed from the constructor's own
    /// naming). Same MAX_TAU=0.002s real cap as NB1's own SetNoiseBlanker1Tau.
    void SetNoiseBlanker2Tau(double tauSeconds);
    /// NB2 hang time, seconds - WDSP's own `SetEXTNOBHangtime`. Same real
    /// cap/reasoning as SetNoiseBlanker1Hangtime.
    void SetNoiseBlanker2Hangtime(double hangtimeSeconds);
    /// NB2 advance time, seconds - WDSP's own `SetEXTNOBAdvtime`. Same real
    /// cap/reasoning as SetNoiseBlanker1Advtime.
    void SetNoiseBlanker2Advtime(double advtimeSeconds);
    /// NB2 backtau, seconds - WDSP's own `SetEXTNOBBacktau`. Same real
    /// reasoning as SetNoiseBlanker1Backtau (no buffer-size cap, IIR
    /// averaging coefficient only).
    void SetNoiseBlanker2Backtau(double backtauSeconds);
    /// NB2 blanking mode - WDSP's own `SetEXTNOBMode` (nobII.c's own real
    /// `xnob` switch, confirmed by direct source read): 0 = "zero", hard
    /// blanking (this channel's own construction-time default); 1-4 are
    /// softer sample-hold/crossfade variants nobII.c implements but this
    /// vendored source doesn't itself name individually in comments.
    void SetNoiseBlanker2Mode(int mode);

    /// Processes one buffer's worth of I/Q samples through the channel's
    /// full RX chain (filter/AGC/demod/etc, per whatever mode is set).
    /// in.I/in.Q must each be exactly WireBufferSize() samples; returns
    /// AudioBufferSize() samples of processed output - EQUAL to
    /// WireBufferSize() in the symmetric (3-arg constructor) case, but
    /// genuinely smaller when wireSampleRate > audioSampleRate (WDSP's own
    /// real `out_size` formula, channel.c's `pre_main_build`:
    /// `in_size * (out_rate / in_rate)` - see the 4-arg constructor's own
    /// remarks). Throws std::invalid_argument if the input size doesn't
    /// match WireBufferSize(). If NB1/NB2 are enabled, applies them to a
    /// local copy of the input FIRST (see SetNoiseBlanker1Enabled's own
    /// remarks) - `in` itself is never mutated.
    [[nodiscard]] IqBuffers Process(const IqBuffers& in);

    /// Same real work as Process() above, written into a caller-owned
    /// `out` instead of returning a fresh IqBuffers - 2026-09-13 perf fix.
    /// `out.I`/`out.Q` are resized to AudioBufferSize() (a no-op allocation-
    /// wise once `out` has been used at least once, same as this class's
    /// own established _nbScratchI/_nbScratchQ pattern above). Process()
    /// itself is now just `IqBuffers out; ProcessInto(in, out); return
    /// out;` - kept as the primary, safe, return-by-value API every
    /// existing caller (tests, tools, and any call site not on this app's
    /// own real-time hot path) still uses unchanged. Callers processing
    /// many buffers per second on a real-time thread (this app's own
    /// RX1/RX2 audio loop) should hold a persistent IqBuffers member and
    /// call this instead, to avoid a fresh heap allocation every buffer.
    void ProcessInto(const IqBuffers& in, IqBuffers& out);

    /// Reads a metering value - see RxaMeterType's own remarks. Safe to
    /// call from a different thread than the one driving Process()
    /// (WDSP's own meter.c guards this internally with a critical section).
    [[nodiscard]] double GetMeter(RxaMeterType meterType) const;

    /// AGC speed/mode - see AgcMode's own remarks for what each preset
    /// actually changes internally. Real live default confirmed from the
    /// user's own known-good reference settings database (`comboAGC` = "Med").
    void SetAgcMode(AgcMode mode);

    /// Sets the AGC threshold directly - the input level (dB, same scale
    /// as RxaMeterType::SAv) at which the AGC curve intersects unity gain.
    /// Confirmed as the exact same native call a reference implementation's
    /// own "AGC-T" auto-threshold feature calls (WDSP's own wcpAGC.c,
    /// SetRXAAGCThresh's own comment: "for line on Thetis's setup" -
    /// WDSP's own comment, kept verbatim).
    void SetAgcThreshold(double threshDb);

    /// The AGC's knee and hang level as WDSP has them now. Empty until SetFilterBandwidth has been called once (the
    /// knee is worked out against the passband's width).
    [[nodiscard]] std::optional<AgcLevels> GetAgcLevels() const;

    /// A test tone in place of the radio's signal, `offsetHz` from the dial (negative for the lower sideband). While on,
    /// the receiver processes the tone as if it had been received. For checking the sound path.
    void SetTestTone(bool on, double offsetHz = 1000.0);

    /// AGC Slope, dB - 0 = hard knee (no further gain variation above
    /// threshold), larger values soften it. Real live default confirmed
    /// from the user's own known-good reference settings database (`udDSPAGCSlope` = 0).
    void SetAgcSlope(int slopeDb);

    /// AGC Hang Threshold, 0-100 - only meaningful while AGC hang is
    /// engaged (Long/Slow/Custom presets). Real live default confirmed
    /// from the user's own known-good reference settings database
    /// (`tbDSPAGCHangThreshold` = 0).
    void SetAgcHangThreshold(int hangThreshold);

    /// AGC Max Gain, dB - WDSP's own SetRXAAGCTop ("for AGC Max Gain in
    /// setup"). Confirmed 2026-08-04 against the user's live known-good
    /// reference Setup > DSP > AGC/ALC screenshot: RX1=67dB, RX2=66dB.
    /// Previously omitted on the (incorrect) assumption WDSP's per-mode
    /// presets covered this - the reference's own Setup dialog exposes it
    /// directly per-mode does NOT override an explicit Top value, so this
    /// needs setting explicitly to match the reference's real behavior.
    void SetAgcMaxGain(double maxGainDb);

    /// Reads back WDSP's own real AGC ceiling (SetRXAAGCTop's own paired
    /// getter, GetRXAAGCTop) - what a known-good reference implementation's
    /// own setAGCThresholdPoint calls right after a threshold push to
    /// learn what WDSP actually derived as
    /// the new ceiling, then writes into its Max Gain/Fixed Gain spinner.
    /// Added 2026-09-05 to let this app's own Auto AGC match that exact
    /// "push threshold, read back top, overwrite the UI spinner" behavior
    /// instead of the app-side ceiling-protect clamp it used before.
    [[nodiscard]] double GetAgcTop() const;

    /// AGC Decay, ms - WDSP's own SetRXAAGCDecay. Real live default (both
    /// RX1/RX2): 250ms.
    void SetAgcDecay(int decayMs);

    /// AGC Hang time, ms - WDSP's own SetRXAAGCHang (distinct from Hang
    /// THRESHOLD above - this is how long hang holds once engaged, not the
    /// level it engages at). Real live default (both RX1/RX2): 250ms.
    void SetAgcHang(int hangMs);

    /// AGC Fixed Gain, dB - WDSP's own SetRXAAGCFixed, the gain applied
    /// when AGC mode is Off. Real live default (both RX1/RX2): 20dB.
    void SetAgcFixed(double fixedGainDb);

    /// RX Squelch ("Syllabic Squelch"/SSQL in WDSP's own naming, `ssql.c`)
    /// - 2026-08-04. NOT a simple S-meter threshold: converts the audio's
    /// own zero-crossing frequency to a voltage and gates on that (a
    /// voice/tone detector, not a signal-strength one) - usable in ANY RX
    /// mode, unlike FM Squelch below. Confirmed directly in this project's
    /// own vendored `third_party/wdsp/Source/ssql.c` (real function names
    /// `SetRXASSQLRun/Threshold/TauMute/TauUnMute`, re-verified 2026-08-16
    /// against that file's own real formulas/comments directly). Off by
    /// default (matches WDSP's own real construction default, `run=0` in
    /// RXA.c's `create_ssql` call).
    void SetSquelchEnabled(bool enabled);

    /// 0.0-1.0 - WDSP's own real author comment in ssql.c: "WU2O testing:
    /// 0.16 is a good default for 'threshold'". Internally halved onto the
    /// native `wthresh` field by WDSP itself (`SetRXASSQLThreshold`) - this
    /// method passes the same 0.0-1.0 UI-scale value WDSP's own comment
    /// describes, not the internal halved one.
    void SetSquelchThreshold(double threshold);

    /// Mute transition time constant, seconds - WDSP's own real
    /// construction default AND author-recommended value (ssql.c: "WU2O
    /// testing: 0.1 is good default value"), reasonable range 0.1-2.0 per
    /// WDSP's own comment.
    void SetSquelchTauMute(double tauMuteSeconds);

    /// Unmute transition time constant, seconds - same WDSP author
    /// guidance as TauMute, reasonable range 0.1-1.0.
    void SetSquelchTauUnMute(double tauUnmuteSeconds);

    /// FM Squelch (`fmsq.c`), 2026-08-14 - genuinely different from
    /// SSQL above: gates on the FM demodulator's own noise-energy estimate
    /// (post-discriminator noise level, the classic "hiss above/below a
    /// carrier" FM squelch), not audio zero-crossing rate - only meaningful
    /// in RxMode::Fm (WDSP's own `xfmsq` runs unconditionally in the RXA
    /// chain, but is a no-op unless this is enabled; SetRXAMode does NOT
    /// touch it either way, so it stays off in every mode until explicitly
    /// enabled here). `SetRXAFMSQRun` itself was already fully implemented
    /// in `fmsq.c` but missing from `fmsq.h` in this vendored WDSP release
    /// - added a header-only declaration there (fmsq.c itself untouched)
    /// rather than reimplementing the toggle.
    void SetFmSquelchEnabled(bool enabled);

    /// WDSP's own real `tail_thresh` - re-verified 2026-08-16 by reading
    /// `SetRXAFMSQThreshold` directly: it also sets `unmute_thresh = 0.9 *
    /// threshold`, NOT halved (an earlier version of this comment wrongly
    /// claimed a halving, "same as SSQL's own threshold/wthresh split" -
    /// that's a genuinely different real scaling factor, not the same
    /// convention). This method passes `thresholdDb` straight through
    /// unchanged either way - the scaling is entirely WDSP's own internal
    /// concern, not something this wrapper needs to replicate or has ever
    /// gotten wrong functionally, only documented wrong.
    void SetFmSquelchThreshold(double thresholdDb);

    /// The CW peaking filter: one of WDSP's four types (guide 5.3.24), peaking one Morse pitch. Off until enabled.
    /// bandwidthHz is the approximate -6 dB width; gain is a multiplier, not dB (2.0 is the program's usual figure).
    /// Narrow settings ring and smear fast Morse; the matched type needs the signal tuned right onto centerHz.
    /// Not a keyer: a receive filter only.
    void SetCwPeakFilter(CwPeakFilterType type, bool enabled, double centerHz, double bandwidthHz, double gain);

    /// FM demod completion, 2026-08-14 - filling in real WDSP fmd.c
    /// functions this app never called before now (see
    /// wdsp_channel.cpp's own extern "C" remarks for the fmd.h header-
    /// oversight fix this required). CTCSS "tone filter" (WDSP's own
    /// real internal field name: `sntch_run`, "subaudible notch") -
    /// deliberately NOT called "CTCSS decode squelch" here: it removes
    /// the subaudible tone from the demodulated audio output, it does
    /// NOT gate/mute audio based on a tone match (WDSP has no such
    /// squelch-by-tone mechanism at all - confirmed by reading fmd.c
    /// directly, not assumed from generic CTCSS terminology elsewhere).
    /// Real WDSP construction default: ON (`sntch_run=1`), 254.1Hz.
    void SetCtcssToneFilterEnabled(bool enabled);
    void SetCtcssToneFilterFreq(double freqHz);

    /// FM limiter - WDSP's own real `SetRXAFMLimRun/Gain`. Genuinely OFF
    /// by default at construction (`lim_run=0` in fmd.c, NOT auto-managed
    /// by SetRXAMode the way the overall FM demod stage's own run flag
    /// is) - unlike TX pre-emphasis (auto-enabled by SetTXAMode when FM
    /// is selected, needs no separate toggle), this stays off in FM RX
    /// mode until explicitly enabled here.
    void SetFmLimiterEnabled(bool enabled);
    void SetFmLimiterGain(double gainDb);

    /// Expected FM deviation (Hz) the demodulator scales against - WDSP's
    /// own real `SetRXAFMDeviation`. Real construction default: 5000.0,
    /// already standard/correct for ham NBFM - only meaningful to change
    /// for a non-standard deviation signal.
    void SetFmDeviation(double deviationHz);

    /// Multi-peak filter (`mpeak`, iir.c), 2026-08-14 - a real, distinct
    /// WDSP module, fully wired into RXA's own processing chain already
    /// (`create_mpeak`, RXA.c) but never exposed by this app before now.
    /// Real construction default is `npeaks=2` with center frequencies
    /// 2125Hz/2295Hz (both 75Hz bandwidth) - the classic amateur RTTY
    /// mark/space tone pair (170Hz shift), not an arbitrary generic
    /// parametric EQ default - this app exposes exactly those two fixed
    /// peaks (filterIndex 0/1) rather than a variable peak count, matching
    /// what the real default is actually FOR. Off by default (matches
    /// WDSP's own real construction default, `run=0`).
    void SetMultiPeakEnabled(bool enabled);

    /// Center frequency (Hz) of peak filter `filterIndex` (0 or 1, per
    /// this app's own fixed 2-peak RTTY mark/space scope above) - WDSP's
    /// own real `SetRXAmpeakFilFreq`.
    void SetMultiPeakFilterFreq(int filterIndex, double freqHz);

    /// Bandwidth (Hz) of peak filter `filterIndex` - WDSP's own real
    /// `SetRXAmpeakFilBw`.
    void SetMultiPeakFilterBandwidth(int filterIndex, double bandwidthHz);

    /// Per-peak enable for filter `filterIndex` - WDSP's own real
    /// `SetRXAmpeakFilEnable` (`iir.c`), 2026-08-16 addition. Independent
    /// of the overall `SetMultiPeakEnabled` run flag above: this toggles
    /// one specific peak within the pair, letting the same two-peak
    /// engine serve either as the RTTY mark/space (Dolly) filter (both
    /// peaks enabled) or as a single-peak CW audio peaking filter (APF -
    /// disable filter 1, tune filter 0 to the CW pitch). Real WDSP
    /// construction default: both peaks enabled (`def_enable[2]={1,1}`,
    /// RXA.c).
    void SetMultiPeakFilterEnabled(int filterIndex, bool enabled);

    /// Gain of peak filter `filterIndex` - WDSP's own real
    /// `SetRXAmpeakFilGain` (`iir.c`), 2026-08-16 addition. Real WDSP
    /// construction default: 1.0 (unity) for both peaks (`def_gain[2]=
    /// {1.0,1.0}`, RXA.c).
    void SetMultiPeakFilterGain(int filterIndex, double gain);

    /// Binaural RX audio (`patchpanel.c`), 2026-08-14 - real WDSP module,
    /// already active as part of the normal output gain-staging chain
    /// (`create_panel` runs with `run=1` unconditionally in RXA.c - this
    /// is NOT a separate opt-in "run" module, it's the always-on final
    /// output stage every RX channel already passes through). Binaural
    /// specifically sets the panel's own `copy` field to 0 (I and Q pass
    /// through as genuinely different signals) vs the real default 1 (I
    /// copied onto Q, both channels identical - i.e. ordinary mono
    /// duplicated to two channels). CONFIRMED CURRENTLY INERT: this app's
    /// own audio output (`WasapiPlayer::Enqueue`) only accepts a single
    /// mono stream, and the RX audio callback only ever reads `out.I`
    /// (main_window.cpp) - `out.Q` is computed by WDSP but never reaches
    /// real speakers. Real, correctly-wired control with no audible
    /// effect until this app's own audio output pipeline is changed to
    /// carry a genuine stereo pair - same category as PureSignal's own
    /// control layer (see that class's own header remarks).
    void SetBinauralEnabled(bool enabled);

    /// Stereo pan, 0.0 (full left) - 0.5 (centered) - 1.0 (full right) -
    /// WDSP's own real `SetRXAPanelPan` (equal-power sine pan law). Same
    /// "inert until stereo audio output exists" caveat as
    /// SetBinauralEnabled above.
    void SetAudioPan(double pan);

    /// RXA "panel" stage output gain, linear multiplier - WDSP's own real
    /// `SetRXAPanelGain1`. Real bug fixed 2026-08-24: RXA.c's own
    /// create_panel call constructs this stage with gain1=4.0 (+12dB)
    /// hardcoded, and this dedicated setter exists specifically so the
    /// calling app can override that creation-time default (another SDR project
    /// calls it explicitly, tied to its own AF makeup gain, defaulting to
    /// unity/1.0) - this app had no wrapper for it at all, so the raw
    /// +12dB default was silently, permanently active on every RX
    /// channel, unconditional and mode/AGC-independent. Push 1.0 (unity)
    /// at connect to match that other project's real default - this app's own AF slider
    /// already does its own separate, correct volume scaling downstream
    /// (WasapiPlayer::SetVolume), so this is purely resetting WDSP's own
    /// stage to a neutral baseline, not a second volume control.
    void SetPanelGain1(double gain);

    /// AGC attack time, ms - WDSP's own real `SetRXAAGCAttack`. Real
    /// construction default: 1ms (0.001s). Rounds out the AGC(adv) row
    /// (Max Gain/Decay/Hang/Fixed already exposed) - Attack was the one
    /// gap left over from that original pass.
    void SetAgcAttack(int attackMs);

    /// Bandpass filter FIR window type - WDSP's own real
    /// `SetRXABandpassWindow`. Real construction default: 1. Same
    /// integer-enum convention as EQ's own wintype (already left
    /// unexposed there too) - WDSP's own header gives no named constants
    /// for the values, so this is exposed as a plain integer, not a
    /// labeled dropdown.
    void SetBandpassWindow(int windowType);

    /// ANR position: pre-AGC (false) or post-AGC (true) - WDSP's own real
    /// `SetRXAANRPosition`. Real construction default: pre-AGC (0). Same
    /// pre/post-AGC placement concept as EMNR's own Position control
    /// already exposed (SetSpectralNoiseReductionPosition).
    void SetNoiseReductionPosition(bool postAgc);

    /// Notch filter (ANF) position: pre-AGC (false) or post-AGC (true) -
    /// WDSP's own real `SetRXAANFPosition`. Same real construction
    /// default/reasoning as SetNoiseReductionPosition above.
    void SetNotchFilterPosition(bool postAgc);

    /// AM/SAM Fade Leveler - WDSP's own `SetRXAAMDFadeLevel` (real WDSP
    /// naming: `levelfade`), 2026-08-04. Only affects RxMode::Am/Sam
    /// (WDSP's own `SetRXAMode` already manages the AMD stage's run/mode
    /// flags internally when those modes are selected - see this
    /// project's own real source-read confirming SetRXAMode's real body,
    /// no separate "enable AM/SAM demod" call needed here). Real WDSP
    /// construction default AND the user's own live known-good reference
    /// config: ON.
    void SetAmSamFadeLevelerEnabled(bool enabled);

    /// AM/SAM Sideband Select - WDSP's own `SetRXAAMDSBMode`. Only
    /// meaningful in SAM mode (confirmed directly in amd.c's own xamd()
    /// switch - AM mode ignores sbmode entirely). 0=both sidebands
    /// (LSB+USB), 1=LSB, 2=USB - real WDSP construction default AND the
    /// user's own live known-good reference config: 0 (both).
    void SetAmSamSidebandMode(int sidebandMode);

    /// DC Block (carrier-block) - WDSP's own `SetRXACBLRun` (`cblock.c`).
    /// Real WDSP construction default is OFF, but the user's own live
    /// known-good reference config has it ON for both RX1/RX2 - use the
    /// real live value, not the construction default, matching this
    /// project's own established "prefer confirmed live config over WDSP's
    /// own construction default" discipline. NOTE: WDSP's own real
    /// `SetRXACBLPosition` (Before/After AGC toggle, confirmed present in
    /// a known-good reference implementation's own newer vendored WDSP
    /// copy) does NOT exist in this project's own vendored WDSP source
    /// (`cblock.c`/`cblock.h` have no
    /// Position function at all - a genuine version gap, not an omission)
    /// - this project's own fixed RXA pipeline order already runs DC
    /// block AFTER AGC unconditionally (confirmed directly in RXA.c's own
    /// `xrxa()`), which happens to already match the user's own live
    /// "After AGC" setting, so this isn't a real fidelity gap in practice,
    /// just an unexposed (and currently non-selectable) toggle.
    void SetDcBlockEnabled(bool enabled);

    /// AM Squelch (AMSQ, `amsq.c`) - a genuinely DIFFERENT real WDSP
    /// squelch mechanism from SSQL above (averages raw signal LEVEL, not
    /// SSQL's zero-crossing voice/tone detection - confirmed directly in
    /// amsq.c's own real algorithm). Off by default (WDSP's own real
    /// construction default).
    void SetAmSquelchEnabled(bool enabled);

    /// AMSQ threshold, dB - WDSP's own `SetRXAAMSQThreshold`, internally
    /// converts via `10^(threshold/20)` (confirmed directly in amsq.c).
    void SetAmSquelchThreshold(double thresholdDb);

    /// AMSQ max tail length, seconds - WDSP's own `SetRXAAMSQMaxTail`.
    /// Real WDSP construction default is 1.5s, but the user's own live
    /// known-good reference config ("RX AM/SSB Max Squelch Tail") has it
    /// at 0.1s - use the real live value, not the construction default.
    void SetAmSquelchMaxTail(double tailSeconds);

    /// Notch Filter (ANF, `anf.c`) - an adaptive LMS notch that finds and
    /// removes a narrowband interfering tone (a heterodyne/carrier)
    /// automatically. Off by default (WDSP's own real construction
    /// default). No real live reference value confirmed for this tab (not
    /// screenshotted this session) - real WDSP construction defaults used
    /// throughout, not guessed.
    void SetNotchFilterEnabled(bool enabled);

    /// taps/delay/gain/leakage - WDSP's own real `SetRXAANFVals` (gain
    /// maps to the LMS filter's own `two_mu` step size, leakage maps to
    /// `gamma` - confirmed directly in anf.c). Real WDSP construction
    /// defaults: taps=64, delay=16, gain=0.0001, leakage=0.1.
    void SetNotchFilterVals(int taps, int delay, double gain, double leakage);

    /// Noise Reduction (ANR, `anr.c`) - WDSP's "classic" LMS-based NR
    /// (a known-good reference implementation's own real UI commonly
    /// labels this "NR", distinct from the newer spectral NR2/EMNR below).
    /// Off by default (WDSP's own real
    /// construction default).
    void SetNoiseReductionEnabled(bool enabled);

    /// taps/delay/gain/leakage - WDSP's own real `SetRXAANRVals`, same
    /// real field mapping as SetNotchFilterVals (two_mu/gamma). Real WDSP
    /// construction defaults: taps=64, delay=16, gain=0.0001, leakage=0.1.
    void SetNoiseReductionVals(int taps, int delay, double gain, double leakage);

    /// RX (Graphic) EQ on/off - WDSP's own `SetRXAEQRun`. Real reference
    /// property `RXEQOn`, confirmed directly in a known-good reference
    /// implementation's HL2 fork's own `radio.cs` - defaults to false,
    /// matching WDSP's own real construction default exactly (no fidelity
    /// gap).
    void SetRxEqEnabled(bool enabled);

    /// Sets all 10 RX EQ band gains at once, dB, plus an overall preamp/
    /// anchor gain - WDSP's own real legacy `SetRXAGrphEQ10` (the ACTIVE
    /// real RX EQ call the reference implementation itself uses, confirmed
    /// directly in its own `radio.cs` - `RXEQ10` real property, `int[11]`),
    /// NOT the arbitrary-
    /// frequency `SetRXAEQProfile` the TX side uses (`TxChannel::
    /// SetEqProfile`) - RX EQ's own 10 band frequencies are FIXED
    /// internally by WDSP itself at real ISO-standard centers (32/63/125/
    /// 250/500/1000/2000/4000/8000/16000Hz, confirmed directly in this
    /// project's own vendored `eq.c`), not caller-supplied like TX's own
    /// arbitrary ladder. `bandGainsDb` must be exactly 10 elements (index
    /// 0 in WDSP's own real array is the preamp/anchor gain, handled
    /// internally so callers only think in terms of "10 real bands" -
    /// same calling convention TX's own `SetEqProfile` already
    /// established). Real reference default (confirmed in `radio.cs`:
    /// `rx_eq10 = new int[11]`, C#'s own zero-initialized array) is flat -
    /// all gains 0dB, matching WDSP's own construction default too.
    /// Throws std::invalid_argument if bandGainsDb isn't exactly 10
    /// elements.
    void SetRxEqGains(int preampDb, std::span<const int> bandGainsDb);

    /// The receive equaliser as a free curve (WDSP `SetRXAEQProfile`): any frequencies, rising, with a gain at each, dB. Replaces
    /// the ten bands until SetRxEqGains is called again. Needs at least two points and the same count of each.
    void SetRxEqCurve(int preampDb, std::span<const double> freqsHz, std::span<const double> gainsDb);

    /// Broadcast FM (RxMode::Wbfm, left in I and right in Q), for radios that tune that far. De-emphasis: Europe and most of the
    /// world 50 us, the Americas 75 us. NOT USABLE ON REAL BROADCASTS YET, and not offered in the app: this class runs WDSP at 48 kHz,
    /// which cuts a station (about 200 kHz wide) down before it is demodulated and has no room for the stereo part (to 53 kHz).
    void SetWideFmDeemphasis(bool enabled, bool americas);
    [[nodiscard]] bool WideFmStereo() const;

    /// Expert noise blanker (SNB) settings. WDSP's own values: 2 passes, bridge 10, 2 samples before and after, multiplier 0.5.
    void SetSpectralNoiseBlankerExpert(int passes, int bridge, int before, int after, double powerMultiplier);

    /// The strongest signal the AGC expects, dB (0 = full scale, WDSP's own value).
    void SetAgcMaxInputLevel(double db);

    /// Neural noise reduction values WDSP marks as meant for testing: gain smoothing times (0 = none), level adaption time
    /// (2 s) and strength knee (10 dB).
    void SetNeuralNoiseReductionExpert(double attackMs, double releaseMs, double adaptSeconds, double kneeDb);

    /// Spectral Noise Reduction (EMNR, "extended minimum noise reduction",
    /// `emnr.c` - a known-good reference implementation's own real UI
    /// commonly labels this "NR2"). Off by
    /// default (WDSP's own real construction default).
    void SetSpectralNoiseReductionEnabled(bool enabled);

    /// Gain computation method - WDSP's own real `SetRXAEMNRgainMethod`
    /// (`emnr.c`'s own `g.gain_method` switch, 4 real cases, none of them
    /// named in the vendored source - re-verified 2026-08-16 by reading
    /// `calc_gain`'s own switch body directly rather than trusting a UI-
    /// ordering guess): case 0 is a Bessel-function (I0/I1) short-time
    /// spectral amplitude estimator with a bias-correction ("witch hat")
    /// term - the classic MMSE-STSA form; case 1 uses the exponential
    /// integral `e1xb` (E1(x)) in its closed form - the standard Log-MMSE
    /// form; case 2 is table-driven (`getKey` lookups against precomputed
    /// `GG`/`GGS` tables), a numerically different approach from cases 0/1;
    /// case 3 is confirmed "Trained" - it's the only case that reads
    /// `zeta_thresh`/calls `getZeta` and produces a binary 1.0/0.0 mask,
    /// matching SetSpectralNoiseReductionTrainedParams's own two knobs
    /// below. `RXA.c`'s own `create_emnr` construction call passes 2 here
    /// - real value 2 is genuinely WDSP's OWN construction default, not
    /// something that differs from it (an earlier version of this comment
    /// claimed otherwise without checking). No UI combo box exposes these
    /// as labeled options in this app (checked directly) - only the raw
    /// integer matters functionally, and `2` is what's pushed at connect
    /// (main_window.cpp), matching the real live value found via the
    /// user's own known-good reference Setup > DSP > NR/ANF tab.
    void SetSpectralNoiseReductionGainMethod(int method);

    /// Noise-power-estimation method - WDSP's own real
    /// `SetRXAEMNRnpeMethod` (`emnr.c`'s own `g.npe_method`, 3 real
    /// cases: `LambdaD`/`LambdaDs`/`LambdaDl` - not otherwise named in the
    /// vendored source). Real live value pushed at connect: 0.
    void SetSpectralNoiseReductionNpeMethod(int method);

    /// Artifact Eliminator sub-stage on/off - WDSP's own real
    /// `SetRXAEMNRaeRun`. `RXA.c`'s own `create_emnr` construction call
    /// passes 1 (ON) here - re-verified 2026-08-16 by reading that call
    /// site directly; an earlier version of this comment claimed the
    /// construction default was off, which was wrong. This app pushes
    /// `true` unconditionally at connect either way (main_window.cpp), so
    /// the app's own real behavior was never affected by that inaccuracy.
    void SetSpectralNoiseReductionArtifactEliminatorEnabled(bool enabled);

    /// Where in the RX chain NR2 (and the shared NR/ANF position setting
    /// a known-good reference implementation's own UI groups with it)
    /// runs - WDSP's own real `SetRXAEMNRPosition`. `postAgc`: false =
    /// Pre-AGC (real live reference value), true = Post-AGC.
    void SetSpectralNoiseReductionPosition(bool postAgc);
    /// Behind the AGC, NR2 takes the AGC's gain changes out of what it judges the noise by. On unless told otherwise.
    void SetSpectralNoiseReductionAgcTracking(bool enabled);
    /// The same for NNR behind the AGC.
    void SetNeuralNoiseReductionAgcTracking(bool enabled);
    /// For tests only: NNR hands the sound through unchanged, with its usual delay.
    void SetNeuralNoiseReductionPassthrough(bool enabled);

    /// Post-processing sub-stage (a known-good reference implementation's
    /// own real UI label: "Noise post proc") - WDSP's own real
    /// `SetRXAEMNRpost2Run/Factor/Nlevel/Taper/
    /// Rate` (`emnr.c`), grouped into one call matching this file's own
    /// `SetNotchFilterVals`-style convention for a stage's multi-param
    /// surface. `factor`/`level`/`taper` are 0-100 (WDSP itself divides by
    /// 100 internally - confirmed directly in `emnr.c`); `rateSeconds` is
    /// a decay time constant, clamped to >=0.2s by WDSP itself. Real live
    /// reference values (post-processing itself currently OFF, but its own
    /// parameters retain real non-default values ready for if it's turned
    /// on): enabled=false, level=15.0, factor=15.0, rateSeconds=5.0,
    /// taper=12.0.
    void SetSpectralNoiseReductionPostProcessing(bool enabled, double level, double factor, double rateSeconds, double taper);

    /// "Trained" gain method's own two parameters - WDSP's own real
    /// `SetRXAEMNRtrainZetaThresh`/`SetRXAEMNRtrainT2` (`emnr.c`). Only
    /// meaningful while GainMethod is set to Trained (3) - harmless to set
    /// otherwise, same "set unconditionally, only meaningful in the right
    /// mode" treatment already used elsewhere in this project (e.g. TX's
    /// own CTCSS frequency). Real live reference values: zetaThresh=-0.5,
    /// t2=0.20 (retained even though Gamma, not Trained, is the real
    /// active gain method).
    void SetSpectralNoiseReductionTrainedParams(double zetaThresh, double t2);
    /// NR2's artifact eliminator tuning (WDSP's aepf). When less than `threshold` of the power gets through NR2, its gains are
    /// averaged over neighbouring frequencies, over more of them the less gets through: up to about 1 + 2 x `reach` of them.
    /// WDSP's own values: 0.75 and 20. threshold is held above zero (WDSP divides by it).
    void SetSpectralNoiseReductionArtifactTuning(double threshold, double reach);

    /// Neural Noise Reduction (NNR), new in WDSP 2.10 - a trained neural
    /// network that masks noise per frame (`nnr.c`/`nnet.c`, weights built
    /// into WDSP, no external model file). Independent of NR/NR2/SNB - any
    /// combination can run. Off by default (WDSP's own construction default).
    /// `SetRXANNRRun` flushes the network's streaming state on every change,
    /// so toggling it is a clean restart, not a glitch.
    void SetNeuralNoiseReductionEnabled(bool enabled);

    /// Model choice - WDSP's own real `SetRXANNRModel` slot: 0 = Standard
    /// (built-in default), 1 = Premium (roughly 2x the model size and CPU -
    /// upstream warns it is too heavy for Pi-class CPUs). An unloaded/invalid
    /// slot is ignored by WDSP (stays on the current model). Returns the slot
    /// actually in use afterwards.
    int SetNeuralNoiseReductionModel(int slot);

    /// Where NNR sits relative to the AGC - `SetRXANNRPosition`.
    /// false = pre-AGC (0), true = post-AGC (1, WDSP's construction default).
    void SetNeuralNoiseReductionPosition(bool postAgc);

    /// Tuning surface (WDSP's own clamps apply): `strength` = `SetRXANNRAlpha`
    /// (0..4, 1.0 default - how hard the predicted mask is applied),
    /// `maskFloorDb` = `SetRXANNRMaskFloor` (default -25 dB - the deepest cut
    /// NNR will make), `maxGainDb` = `SetRXANNRMaxGain` (0..24, 12 default -
    /// the most any bin is allowed to be boosted back up).
    void SetNeuralNoiseReductionParams(double strength, double maskFloorDb, double maxGainDb);

    /// Spectral Noise Blanker (SNB) on/off - WDSP's own real
    /// `SetRXASNBARun` (`snb.c`), 2026-08-07. A genuinely DIFFERENT real
    /// WDSP-native feature from the classic impulse Noise Blanker (NB1/
    /// NB2, `SetNoiseBlanker1/2Enabled` below - those DO exist in this
    /// project's own vendored WDSP source, `nob.c`/`nobII.c`, found and
    /// wired up 2026-08-16; an earlier version of this comment claimed
    /// otherwise, before that search was redone properly). SNB runs
    /// directly inside `xrxa()`'s own real signal-flow order (confirmed
    /// by reading `RXA.c` directly), between FM squelch and RX EQ.
    /// User-confirmed real, active use ("i actually do use SNB") - WDSP's
    /// own construction default is off; defaults to ON here instead,
    /// following that explicit confirmation (no separate `chkSNB`-style
    /// enable key was found in the live known-good reference database to
    /// independently corroborate the exact persisted checkbox state, only
    /// the two threshold values below - the user's own direct statement is
    /// the real source for defaulting this on, not a DB read).
    void SetSpectralNoiseBlankerEnabled(bool enabled);

    /// SNB's two real detection thresholds - WDSP's own real
    /// `SetRXASNBAk1`/`SetRXASNBAk2` (`snb.c`). Real live reference values
    /// confirmed directly in the live database (`udDSPSNBThresh1`/
    /// `udDSPSNBThresh2`): threshold1=8.0, threshold2=20.0 - both exactly
    /// matching WDSP's own construction defaults (the user has never
    /// customized these away from default), so this call is a genuine
    /// real-value match, not an untested guess, even though the numbers
    /// happen to equal the defaults.
    void SetSpectralNoiseBlankerThresholds(double threshold1, double threshold2);

    /// Main RX bandpass filter tap count (WDSP's own real `nc`, confirmed
    /// via `SetRXABandpassNC`) - 2026-08-05. Real WDSP construction
    /// default here is `max(2048, dsp_size)`, but the user's own live
    /// known-good reference config uses 4096 uniformly across every real mode category
    /// (CW/Phone/Digi/FM, both RX and TX) - confirmed directly in the
    /// user's own live database.xml. NOT patched at construction time the
    /// way this project's own vendored `TXA.c` already was for TX
    /// (2026-07-25 commit, see that file's own real comment) - RX's
    /// channel is only ever constructed ONCE per session (unlike TX,
    /// which is rebuilt on every key-up, where paying a real filter-
    /// recompute cost per-key-up was the actual reason to fix the
    /// CONSTRUCTION default there) - a single live call after connect
    /// pays that same one-time cost without needing to touch vendored
    /// WDSP source for RX too.
    /// WDSP's own internal DSP block size (distinct from WireBufferSize/
    /// AudioBufferSize, which are the Process() I/O contract and never
    /// change here) - WDSP's real `SetDSPBuffsize`, 2026-08-23. Rebuilds
    /// only the channel's pre_main/post_main stages (confirmed by direct
    /// read of channel.c), same "live rebuild, I/O size unaffected"
    /// pattern already established by SetBandpassFilterTaps below. This is
    /// a known-good reference implementation's real per-mode-category
    /// "Buffer Size" Setup control (real live values: SSB/AM 64/64 RX/TX,
    /// FM 256/128, CW 64 RX-only, Digital 64/64 - confirmed directly in
    /// its own backing fields) - safe to call after connect/on mode change, unlike
    /// WireBufferSize which is fixed at construction (OpenChannel).
    void SetDspBufferSize(int size);

    void SetBandpassFilterTaps(int nc);

    /// Main RX bandpass filter type - WDSP's own real `SetRXABandpassMP`
    /// ("minimum phase" flag). Real WDSP construction default is 0
    /// (Linear Phase), but the user's own live known-good reference config
    /// uses "Low Latency" (minimum phase, `mp=1`) uniformly - same real
    /// live-value source as SetBandpassFilterTaps's own remarks. This is
    /// the SAME real fix this project's own vendored `TXA.c` already
    /// received for TX on 2026-07-25 - RX simply never got the
    /// equivalent treatment until now.
    void SetBandpassFilterLowLatency(bool minimumPhase);

    /// Every receive filter minimum phase (true) or linear phase (false), WDSP's `RXASetMP`: the main passband and notch filter
    /// (which SetBandpassFilterLowLatency does not reach), and the noise blanker, FM and FM squelch filters. After turning it off,
    /// apply SetBandpassFilterLowLatency again: this sets that filter too. A repeat of the present setting does nothing.
    void SetAllFiltersLowDelay(bool minimumPhase);

    /// FM RX audio filter edges, Hz - WDSP's own `SetRXAFMAFFilter`. Defines
    /// the audio frequency band passed after demodulation. Standard range
    /// lowHz 300-500Hz, highHz 2500-4000Hz for voice (real live reference
    /// defaults). FM-mode-only feature.
    void SetFmAudioFilterEdges(double lowHz, double highHz);

    /// How long Process() blocks have taken (the whole receive chain, noise reduction included), against the time each block of
    /// samples lasts. Any thread. Counted since the channel was made or ResetTiming().
    struct BlockTiming {
        double meanMs = 0.0, maxMs = 0.0, budgetMs = 0.0;
        std::uint64_t blocks = 0, overBudget = 0;   // overBudget: blocks that took longer than the audio in them lasts
    };
    [[nodiscard]] BlockTiming Timing() const;
    /// True when five or more blocks in the last five seconds took longer than their audio lasts: the chain is not keeping up.
    [[nodiscard]] bool FallingBehind() const;
    void ResetTiming();

    [[nodiscard]] int Channel() const noexcept { return _channel; }
    /// Alias for WireSampleRate() - kept for the symmetric (3-arg
    /// constructor) case's own existing callers/tests, where the two
    /// rates are equal anyway.
    [[nodiscard]] int SampleRate() const noexcept { return _wireSampleRate; }
    /// Alias for WireBufferSize() - same reasoning as SampleRate() above.
    [[nodiscard]] int BufferSize() const noexcept { return _wireBufferSize; }
    [[nodiscard]] int WireSampleRate() const noexcept { return _wireSampleRate; }
    [[nodiscard]] int AudioSampleRate() const noexcept { return _audioSampleRate; }
    [[nodiscard]] int WireBufferSize() const noexcept { return _wireBufferSize; }
    /// Process()'s own real output sample count - see its own remarks.
    [[nodiscard]] int AudioBufferSize() const noexcept { return _audioBufferSize; }

private:
    void NoteBlock(std::int64_t nanoseconds);
    std::atomic<std::uint64_t> _timeBlocks{0}, _timeOver{0}, _timeSumNs{0}, _timeMaxNs{0};
    std::atomic<std::int64_t> _timeWindowStartMs{0}, _timeLastOverMs{0};   // the five-second window of over-budget blocks
    std::atomic<int> _timeWindowOver{0};

    int _channel;
    int _wireSampleRate;
    int _audioSampleRate;
    int _wireBufferSize;
    bool _allFiltersLowDelay = false;   // SetAllFiltersLowDelay
    double _passbandHz = 0.0;   // as last given to SetFilterBandwidth
    int _audioBufferSize;

    // NB1/NB2 (classic time-domain blankers) - see SetNoiseBlanker1Enabled's
    // own remarks. Tracked here (not read back from WDSP) purely to skip
    // the real per-buffer interleave/deinterleave cost in Process() when
    // both are off - matches nob.c/nobII.c's own EXT id-table using this
    // channel's index, no separate id bookkeeping needed. Scratch buffers
    // sized once at construction (WireBufferSize()) and reused every
    // Process() call rather than allocating fresh vectors on the hot path.
    bool _nb1Enabled = false;
    bool _nb2Enabled = false;
    std::vector<float> _nbScratchI;
    std::vector<float> _nbScratchQ;
    // Interleaved I/Q as doubles (2 * wire buffer size) for WDSP's xanbEXT/xnobEXT. NOT WDSP's legacy
    // xanbEXTF/xnobEXTF: those copy through a fixed 2048-sample internal buffer, and this app's wire buffer is 4096.
    std::vector<double> _nbInterleaved;
};

} // namespace hl2::wdsp
