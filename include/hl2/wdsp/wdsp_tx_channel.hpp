#pragma once

#include <array>
#include <atomic>
#include <span>
#include <string>
#include <vector>

#include "hl2/wdsp/wdsp_channel.hpp"

// Same direct-native-call approach as RxChannel (see wdsp_channel.hpp's
// own remarks) - no interop/marshaling boundary.
//
// 2026-08-01: the full DSP-stage surface (Leveler, ALC, CESSB,
// Compressor, CTCSS, Two-Tone, arbitrary-frequency TX EQ, CFC compression
// + post-EQ with NURBS curve fitting, Phase Rotator) is now ported too -
// see each method's own remarks for the exact WDSP-native behavior/
// defaults, re-verified 2026-08-16 by reading every stage's own real
// construction-time defaults directly in TXA.c (create_panel/phrot/
// cfcomp/compressor/osctrl/leveler/alc, all confirmed exact) rather than
// trusting inherited documentation.
namespace hl2::wdsp {

/// Modulation mode for a TXA (transmit) channel. Values match WDSP's own
/// `enum txaMode` in TXA.h exactly - passed straight through as an int.
/// NOTE: this is a genuinely different enum from RxMode (TXA has AmLsb/
/// AmUsb where RXA has Fm/Spec/DigL/Sam/Drm/Wbfm at those same numeric
/// slots) - do not reuse RxMode for TX calls.
enum class TxMode : int {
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
    AmLsb = 12,
    AmUsb = 13,
};

/// Metering point for TxChannel::GetMeter. Values match WDSP's own
/// `enum txaMeterType` in TXA.h exactly.
enum class TxaMeterType : int {
    MicPk = 0,
    MicAv = 1,
    EqPk = 2,
    EqAv = 3,
    LvlrPk = 4,
    LvlrAv = 5,
    LvlrGain = 6,
    CfcPk = 7,
    CfcAv = 8,
    CfcGain = 9,
    CompPk = 10,
    CompAv = 11,
    AlcPk = 12,
    AlcAv = 13,
    AlcGain = 14,
    OutPk = 15,
    OutAv = 16,
};

/// A safe RAII wrapper around one WDSP TXA (transmit) channel - the TX
/// counterpart to RxChannel. Kept as a genuinely separate class (not a
/// shared base/type-flag) so no RX call site changes and no shared flag
/// could let an RX/TX mode or meter call get mixed up at compile time -
/// same reasoning RxChannel is a separate class too.
class TxChannel {
public:
    /// channel: index, must be unique across every open channel in the
    /// process (RX and TX channels share the same index space in WDSP).
    /// sampleRate: input/DSP/output rate in Hz. bufferSize: samples per
    /// Process() call (in_size - real-time-responsive granularity).
    /// dspSize: WDSP's internal FFT-based filter/CESSB block size -
    /// DELIBERATELY separate from bufferSize (default 4096). Conflating
    /// these two was a real, hardware-chased bug once (a ~27%
    /// TX-audio-overspeed symptom, 2026-07-25) - do not default dspSize
    /// to bufferSize here.
    /// tDelayUp/tSlewUp/tDelayDown/tSlewDown: non-zero slew defaults
    /// (unlike RxChannel's hardcoded zeros) shape the envelope on
    /// DSP-level start/stop to avoid a hard-edge "click"/spectral
    /// splatter when keying.
    TxChannel(
        int channel, int sampleRate, int bufferSize, int dspSize = 4096,
        double tDelayUp = 0.0, double tSlewUp = 0.005,
        double tDelayDown = 0.0, double tSlewDown = 0.005);
    ~TxChannel();

    TxChannel(const TxChannel&) = delete;
    TxChannel& operator=(const TxChannel&) = delete;
    TxChannel(TxChannel&&) = delete;
    TxChannel& operator=(TxChannel&&) = delete;

    /// Triggers WDSP's own cos^2 up-slew (fade-in), matching the
    /// constructor's tDelayUp/tSlewUp - a known-good reference
    /// implementation calls WDSP.SetChannelState(channel, 1, 0) at the
    /// start of every key-down, not just once at channel
    /// open. This app previously never called this at all after the
    /// channel's own initial construction (which already leaves it
    /// running/state=1) - meaning the fade-in slew this class was built
    /// with has never actually engaged past the very first transmission.
    /// Non-blocking - the fade happens inline in the normal audio
    /// exchange, same as it always has.
    void Start();

    /// Triggers WDSP's own cos^2 down-slew (fade-out) and, if `blocking`
    /// is true, BLOCKS (up to WDSP's own internal 100ms timeout) until
    /// the fade has actually finished flushing through the channel - a
    /// known-good reference implementation calls
    /// WDSP.SetChannelState(channel, 0, 1) BLOCKING as the
    /// very first step of every key-up, specifically so the faded tail
    /// reaches the wire while the radio is still keyed, before MOX drops
    /// (verified directly). Call this BEFORE
    /// _session->StopTx() on PTT/TUNE/2-Tone release - previously nothing
    /// in this app ever called SetChannelState at all after construction,
    /// so the down-slew this class was built with has never engaged,
    /// leaving every key-up a hard, unfaded cutoff (the real cause of a
    /// user-reported "burst of audio on TX release, visible on the
    /// spectrum too" - 2026-08-24).
    void Stop(bool blocking);

    /// Sets the modulation mode (LSB/USB/AM/etc).
    void SetMode(TxMode mode);

    /// Sets the TX bandpass edges in Hz, relative to the channel's
    /// center. Unlike RX's SetFilterBandwidth, no negation happens here -
    /// TXA has one directly-fed filter block, not a dual-function trap -
    /// so callers must pass the final sign-correct values themselves.
    void SetFilterBandwidth(double lowHz, double highHz);

    /// WDSP's own internal DSP block size - see RxChannel::SetDspBufferSize's
    /// own header remarks for the shared real WDSP `SetDSPBuffsize`
    /// mechanism (2026-08-23). DELIBERATELY distinct from this
    /// constructor's own bufferSize/dspSize parameters above - this only
    /// ever changes dsp_size live, never the Process() I/O buffer size.
    /// Real live per-mode-category TX values: SSB/AM 64, FM 128,
    /// Digital 64 (CW TX has no dedicated Setup control - it reuses
    /// whatever's currently active).
    void SetDspBufferSize(int size);

    /// TX filter size, taps.
    void SetFilterTaps(int taps);

    /// TX filter phase type - true = Low Latency (minimum phase), false
    /// = Linear Phase.
    void SetFilterLowLatency(bool lowLatency);

    /// The two FM-only transmit filters (pre-emphasis and the one after the modulator) minimum phase or linear phase.
    /// SetFilterLowLatency does not reach them.
    void SetFmFiltersLowDelay(bool minimumPhase);

    /// Runs one buffer-exchange call: feeds mono mic audio in, gets
    /// modulated TX I/Q out. micIn must be exactly bufferSize samples.
    /// Callers only ever think in mono mic terms - this always passes a
    /// zero-filled Q input internally, since WDSP's own patch panel
    /// (inselect=2) multiplies whatever's in the Q slot by zero
    /// regardless. Throws
    /// std::invalid_argument if micIn's size doesn't match.
    ///
    /// BLOCKS (WaitForSingleObject inside WDSP's own fexchange2) until
    /// real processed output is ready, per the constructor's own
    /// bfo=1 remarks - callers MUST only ever call this from a
    /// dedicated TX DSP pump thread (this project's own TxDspLoop),
    /// never from the mic-capture audio driver's own callback thread,
    /// or a transient WDSP hiccup would stall the driver itself.
    /// error -2 ("internal output ring buffer not ready yet") -
    /// WDSP's own documented "return zero-filled output, don't block"
    /// signal under the OLD bfo=0 behavior - can no longer happen at
    /// all with bfo=1, so every call now returns genuine,
    /// phase-continuous audio, not a placeholder.
    [[nodiscard]] IqBuffers Process(std::span<const float> micIn);

    /// Same real work as Process() above, written into a caller-owned
    /// `out` instead of returning a fresh IqBuffers - 2026-09-13 perf fix,
    /// same reasoning/contract as RxChannel::ProcessInto (see that
    /// method's own remarks). Process() itself is now just
    /// `IqBuffers out; ProcessInto(micIn, out); return out;`. This app's
    /// own TxDspLoop (the real ~750x/sec hot-path caller) should hold a
    /// persistent IqBuffers member and call this instead.
    void ProcessInto(std::span<const float> micIn, IqBuffers& out);

    /// Reads a TX metering point (mic level, ALC, output level).
    [[nodiscard]] double GetMeter(TxaMeterType type) const;

    /// Live CFC compression in dB: the most any voice-band (300-3300 Hz) frequency is being turned down right now, from WDSP's own
    /// per-frequency display-compression data (the same source Thetis's CFC compression display draws). Unlike the CfcGain meter, which
    /// only moves once the stage hard-limits, this reads the actual reduction while speaking. Holds the last value when WDSP has no new data.
    [[nodiscard]] double GetCfcLiveCompressionDb() const;

    [[nodiscard]] int Channel() const noexcept { return _channel; }
    [[nodiscard]] int SampleRate() const noexcept { return _sampleRate; }
    [[nodiscard]] int BufferSize() const noexcept { return _bufferSize; }

    /// TX Leveler on/off - a separate stage from TX ALC (always on,
    /// untouched by this class). OFF by default at channel creation,
    /// matching WDSP's own default.
    void SetLevelerEnabled(bool enabled);
    /// Leveler attack time, milliseconds.
    void SetLevelerAttack(int attackMs);
    /// Leveler decay time, milliseconds.
    void SetLevelerDecay(int decayMs);
    /// Leveler hang time, milliseconds.
    void SetLevelerHang(int hangMs);
    /// Leveler target/ceiling gain, dB.
    void SetLevelerTop(double maxGainDb);

    /// TX ALC on/off. FIX 2026-09-04 (FreeDV plan) - this class used to
    /// say ALC was an "always-on stage, no enable toggle", but WDSP does
    /// expose one (SetTXAALCSt, wcpAGC.c:570/wcpAGC.h:174) - it just isn't
    /// used anywhere in this app's own normal voice-TX path (WDSP still
    /// creates ALC with run=1 at construction, so it stays on by default
    /// unless something calls this). Added for FreeDV, which needs to
    /// force it off - fast gain riding would flatten the modem
    /// waveform's peak-to-average structure.
    void SetAlcEnabled(bool enabled);
    /// TX ALC decay time, milliseconds.
    void SetAlcDecay(int decayMs);
    /// TX ALC target/ceiling gain, dB.
    void SetAlcMaxGain(double maxGainDb);

    /// TX ALC attack time, ms - WDSP's own real `SetTXAALCAttack`. Real
    /// construction default: 1ms.
    void SetAlcAttack(int attackMs);
    /// TX ALC hang time, ms - WDSP's own real `SetTXAALCHang`.
    void SetAlcHang(int hangMs);

    /// TX bandpass filter FIR window type - WDSP's own real
    /// `SetTXABandpassWindow`. Same plain-integer-enum treatment as
    /// RxChannel::SetBandpassWindow (no named constants in WDSP's own
    /// header to expose as labels).
    void SetBandpassWindow(int windowType);

    /// CFC position: pre-EQ (false) or post-EQ (true) - WDSP's own real
    /// `SetTXACFCOMPPosition`. Real construction default: pre-EQ (0).
    void SetCfcPosition(bool postEq);

    /// CESSB (osctrl) on/off - a non-linear lookahead peak divisor.
    void SetCessbEnabled(bool enabled);
    /// TX compressor on/off. Must be enabled alongside SetCessbEnabled
    /// for genuine CESSB - WDSP's own bp2 cleanup filter is gated on
    /// this, not osctrl.
    void SetCompressorEnabled(bool enabled);
    /// TX compressor drive gain, dB.
    void SetCompressorGain(double gainDb);

    /// TX CTCSS encode (sub-audible tone for repeater access) on/off.
    /// Only meaningful in FM mode. Modulation depth is fixed at WDSP's
    /// own compiled 10% default - no live setter exists for it.
    void SetCtcssEnabled(bool enabled);
    /// TX CTCSS tone frequency, Hz.
    void SetCtcssFreq(double freqHz);

    /// FM TX pre-emphasis on/off - WDSP's own `SetTXAFMEmphRun` (1=on, 0=off).
    /// FM-mode-only feature (2026-08-16).
    void SetFmPreEmphasisEnabled(bool enabled);
    /// FM TX pre-emphasis frequency edges, Hz - WDSP's own
    /// `SetTXAFMPreEmphFreqs`. lowHz standard range 300-500Hz, highHz standard
    /// range 2500-4000Hz for voice (real live reference defaults). FM-mode-only.
    void SetFmPreEmphasisFreqs(double lowHz, double highHz);

    /// FM TX audio filter edges, Hz. FM-mode-only. lowHz is a high-pass of this class's own on the mic audio (0 = none): WDSP's FM
    /// transmit passband is symmetric about zero, so it can only limit the top. highHz sets the width of the filter after the
    /// modulator (`SetTXAFMAFFreqs`, deviation + highHz); the caller limits the AUDIO top with SetFilterBandwidth(-high, high).
    /// Does not touch the pre-emphasis edges: WDSP's `SetTXAFMAFFilter` would overwrite them.
    void SetFmTxAfFilter(double lowHz, double highHz);

    /// FM transmit deviation, Hz: how far full-level audio swings the carrier - WDSP's own `SetTXAFMDeviation`
    /// (5000 Hz until set). A CTCSS tone's share of the swing follows it. FM-mode-only.
    void SetFmDeviation(double deviationHz);

    /// AM Carrier Level, percent 0-100 - WDSP's own `SetTXAAMCarrierLevel`
    /// (real linear `c_level` field, WDSP's own construction default
    /// 0.5). Real conversion formula confirmed DIRECTLY in a known-good
    /// reference implementation's source (`udTXAMCarrierLevel_ValueChanged`):
    /// `c_level = sqrt(percent / 100) * 0.5` - at percent=100 this
    /// resolves to exactly 0.5, matching WDSP's own construction default
    /// (not a coincidence - 100% IS WDSP's own "full/normal" carrier
    /// level, just re-expressed on a percent scale). Real live reference
    /// values found across the user's own profiles: 100 (most) and 85 (a
    /// reduced-carrier variant) - only meaningful in AM mode
    /// (`TxMode::AmLsb`/`AmUsb`).
    void SetAmCarrierLevelPercent(double percent);

    /// Two-Tone IMD test signal on/off. Always sets PostGen mode to
    /// two-tone (1) first, since this class never uses PostGen's other
    /// modes (single tone/sweep/etc).
    void SetTwoToneEnabled(bool enabled);
    /// Two-Tone tone frequencies, Hz. WDSP's own compiled defaults are
    /// 900/1700Hz.
    void SetTwoToneFrequencies(double freq1Hz, double freq2Hz);
    /// Two-Tone per-tone magnitudes, linear 0-1 each. WDSP's own
    /// compiled defaults are 0.5/0.5 (combined peak ~1.0).
    void SetTwoToneMagnitudes(double mag1, double mag2);

    /// TUNE mode's carrier on/off, 2026-08-08 - the mechanism a known-good
    /// reference implementation uses (`SetPowerUsingTargetDBM`'s
    /// `case 1: //tune` branch and the
    /// `chkTUN.Checked` PostGenRun toggle right after it) - built directly
    /// from that real mechanism, per explicit instruction to
    /// use a working reference as the sole source of truth (an earlier, different approach
    /// - a custom tone generator fed through the normal mic-audio chain -
    /// was considered and dropped in favor of this one). Real
    /// HERMESLITE-specific finding: the reference does NOT drive TUNE power via
    /// the normal TX drive-level register at all for low tune-power
    /// settings (the HL2's own attenuator is too coarse) - instead it
    /// uses PostGen's single-tone generator (mode 0, the SAME real WDSP
    /// feature `SetTwoToneEnabled` above already uses for two-tone,
    /// just a different mode) as the entire TX audio source, with the
    /// drive register pushed to 0 and the tone's own magnitude as the
    /// sole real power control. (Update 2026-09-12/25: this app now also
    /// steps the drive register from the same 0-100 percent, and the
    /// percent -> register/magnitude maths is this project's own - see
    /// `ComputeTunePower`; only the PostGen single-tone method itself is
    /// described here.) Always sets PostGen mode to single-tone
    /// (0) first, mutually exclusive with `SetTwoToneEnabled` (same
    /// underlying PostGen generator, undefined which wins if both are
    /// enabled - callers must only ever set one).
    void SetTuneToneEnabled(bool enabled);
    /// TUNE tone frequency, Hz - WDSP's own real compiled default
    /// (`create_gen`'s `tone.freq = 1000.0`) is what the reference
    /// implementation actually uses (it never overrides `TXPostGenToneFreq` on
    /// the TUNE path at all), so 1000Hz here is a genuine sourced value,
    /// not an invented placeholder.
    void SetTuneToneFrequency(double freqHz);
    /// TUNE tone magnitude, linear 0-1 (1.0 = digital full scale; never
    /// pass more). As of 2026-09-25 the value comes from this project's
    /// own maths, `ComputeTunePower` (app/hl2_gui/radio_constants.hpp): it
    /// rises linearly from 0.4 at 0 percent to exactly 1.0 at 100 percent
    /// (it replaced an earlier formula borrowed from another application
    /// that could exceed full scale). Callers should take the magnitude
    /// from that function rather than invent their own scale - see
    /// MainWindow's own TUNE wiring remarks for where the live value
    /// comes from.
    void SetTuneToneMagnitude(double mag);

    /// TX Graphic EQ on/off (the arbitrary-frequency "eqp" partitioned
    /// overlap-save stage, TXA's own pre-EQ). OFF by default, matching
    /// WDSP's own default.
    void SetEqEnabled(bool enabled);
    /// Sets all 10 EQ band frequency/gain pairs plus an overall preamp
    /// gain at once. frequenciesHz/gainsDb must each have exactly 10
    /// elements - index 0 in WDSP's own array is an internal preamp/
    /// anchor pair, handled internally so callers only think in terms
    /// of "10 real bands". Frequencies are fully caller-supplied, not
    /// fixed like the RX 10-band EQ's ISO ladder. Throws
    /// std::invalid_argument if either array isn't exactly 10 elements.
    void SetEqProfile(double preampDb, std::span<const double> frequenciesHz, std::span<const double> gainsDb);

    /// TX CFC (Compression Frequency Companding) master on/off. OFF by
    /// default, matching WDSP's own default. The post-EQ half
    /// additionally needs SetCfcPostEqEnabled - it cannot run while
    /// this is off, but can be independently off while this is on
    /// (compressor-only use).
    void SetCfcEnabled(bool enabled);
    /// Post-compression parametric EQ half of CFC, on/off. Has no
    /// effect unless SetCfcEnabled is also on.
    void SetCfcPostEqEnabled(bool enabled);
    /// Sets every CFC node at once: shared frequencies (Hz), per-node
    /// compressor gain (dB, WDSP itself clamps this to >= 0), and
    /// per-node post-EQ gain (dB, unclamped). All three spans must be
    /// the same length (the node count - WDSP allows up to 256).
    /// Throws std::invalid_argument if the lengths don't match.
    void SetCfcProfile(std::span<const double> frequenciesHz, std::span<const double> compDb, std::span<const double> postEqDb);
    /// Flat gain applied before the compressor, dB.
    void SetCfcPrecomp(double precompDb);
    /// Flat gain applied before the post-EQ, dB.
    void SetCfcPrePeq(double prePeqDb);
    /// (Re)initializes the compressor curve's NURBS fit - reads the
    /// node count WDSP already has internally from the most recent
    /// SetCfcProfile call, so this must be called AFTER that (not
    /// before) whenever the node count itself changed. Fixed degree/
    /// repeat/method (cubic, not user-configurable), matching WDSP's
    /// own channel-creation call.
    void InitCfcCompCurve();
    /// Per-node curve-fit weight for the compressor (the UI's per-node
    /// "Q").
    void SetCfcCompWeights(std::span<const double> weights);
    /// 1024 (X,Y) points tracing the actual fitted compressor curve,
    /// for rendering. x and y must each be exactly 1024 elements -
    /// WDSP's own create_cfcomp hardcodes this point count. Throws
    /// std::invalid_argument otherwise.
    void GetCfcCompCurve(std::span<double> x, std::span<double> y);
    /// Same as InitCfcCompCurve, for the post-EQ curve.
    void InitCfcPostEqCurve();
    /// Per-node curve-fit weight for the post-EQ.
    void SetCfcPostEqWeights(std::span<const double> weights);
    /// Same as GetCfcCompCurve, for the post-EQ curve.
    void GetCfcPostEqCurve(std::span<double> x, std::span<double> y);

    /// Phase rotator on/off - reduces speech's peak-to-average ratio
    /// ahead of any gain-shaping stage. WDSP's own raw default: off,
    /// 338Hz corner, 8 stages.
    void SetPhaseRotatorEnabled(bool enabled);
    /// Corner frequency, Hz. WDSP's own `SetTXAPHROTCorner` (phrot.c)
    /// silently clamps this to [50.0, 2000.0] Hz before applying it -
    /// values outside that range are not rejected, just snapped to the
    /// nearest bound.
    void SetPhaseRotatorCorner(double frequencyHz);
    /// Number of allpass stages.
    void SetPhaseRotatorStages(int stages);
    /// Reverses the rotation direction.
    void SetPhaseRotatorReverse(bool reverse);
    /// Auto-optimizer on/off - continuously adjusts the corner
    /// frequency toward minimum waveform asymmetry.
    void SetPhaseRotatorAutoMode(bool enabled);

    /// Resets the auto-optimizer's accumulated tracking state AND the
    /// corner frequency itself (WDSP's real `SetTXAPHROTAutoReset`,
    /// phrot.c: calls `recalc_fc(a, PHROT_FC_DEFAULT)`) - the corner
    /// frequency silently snaps back to WDSP's own default, 338.0 Hz,
    /// not just the optimizer's internal state. A one-shot action, not a
    /// persistent setting (no "on/off" value, just fires once per call).
    /// Real use case: after changing mic/audio chain, or if auto-mode has
    /// drifted somewhere unhelpful, forces it to start re-adapting from
    /// scratch rather than waiting for its own internal averaging to
    /// slowly walk back. Callers displaying the corner frequency (e.g. a
    /// spinbox) should re-read it after calling this, since it changes
    /// out from under whatever was last set via SetPhaseRotatorCorner.
    void ResetPhaseRotatorAuto();

    /// Live asymmetry telemetry, 2026-08-14 - WDSP's real
    /// `GetTXAPHROTAsymmetry`, the actual signal the auto-optimizer
    /// tracks. in/out Pos/Neg are the positive/negative peak levels
    /// measured before and after rotation; Ratio is neg/pos (1.0 = fully
    /// symmetric, WDSP's own optimization target); CurrentFc is the
    /// auto-optimizer's own live corner frequency (only moves away from
    /// whatever SetPhaseRotatorCorner last set if AutoMode is on);
    /// AutoStep is the optimizer's own current step size (shrinks as it
    /// converges). All meaningful only while actually transmitting - idle
    /// RX audio has no phase-rotator signal to measure.
    struct AsymmetryReadout {
        double inPos = 0.0;
        double inNeg = 0.0;
        double inRatio = 0.0;
        double outPos = 0.0;
        double outNeg = 0.0;
        double outRatio = 0.0;
        double currentFc = 0.0;
        double autoStep = 0.0;
    };
    [[nodiscard]] AsymmetryReadout GetPhaseRotatorAsymmetry() const;

    /// TX DEXP ("vox-dexp" in WDSP's own terms) - a noise-gate/downward-
    /// expander that runs ahead of the WHOLE TXA chain (mic gain/CFC/EQ/
    /// Leveler/Compressor/ALC all happen downstream of it, not inside
    /// it), confirmed against a known-good reference implementation's
    /// native source (`xdexp(tx)` runs before `fexchange0`, in-place on the
    /// raw mic buffer). WDSP's own create_dexp/xdexp API has a completely
    /// separate id space (`pdexp[]`) from the TXA channel array this
    /// class's other methods address - Process() reuses `channel` as the
    /// dexp id too, matching that reference's own real convention
    /// (`create_dexp(i, ...)` using the same transmitter index `i`).
    ///
    /// Deliberately NOT wired here: WDSP's own `run_vox`/`pushvox`
    /// (auto-triggers PTT from detected speech - a genuinely separate
    /// feature this project has no infrastructure for and which would
    /// conflict with its own "no unattended TX" rule) and anti-vox (no
    /// anti-vox audio feed exists anywhere in this app). Both are created
    /// permanently off (`run_vox=0`, `antivox_run=0`, `pushvox=nullptr`) -
    /// this project's own established "not asked for, separate
    /// feature, deferred" pattern for other real protocol gaps (e.g. amp
    /// band-follow in the hardware controllers).
    ///
    /// OFF (`run_dexp=0`) by default at construction, matching the
    /// reference implementation's own real `create_dexp` call ("dexp
    /// initially set to OFF") - every other creation-time numeric default
    /// below is also copied directly from that same real call, not WDSP
    /// library defaults or a guess (no live dump of the user's own real,
    /// on-air DEXP settings was available - only that DEXP was confirmed
    /// ON in their live profile during an earlier ground-truth session;
    /// rather than fabricate specific numbers for that, this stage ships
    /// off by default with the reference implementation's own real
    /// starting values, same as every other stage in this class that
    /// started this way before being dialed in against the real profile).
    void SetDexpEnabled(bool enabled);
    /// Detector smoothing time-constant, seconds. Real reference
    /// create_dexp default: 0.01s.
    void SetDexpDetectorTau(double seconds);
    /// Attack time, seconds. Real reference default: 0.025s.
    void SetDexpAttackTime(double seconds);
    /// Release time, seconds. Real reference default: 0.100s.
    void SetDexpReleaseTime(double seconds);
    /// Hold time, seconds. Real reference default: 1.000s.
    void SetDexpHoldTime(double seconds);
    /// Expansion ratio, linear (high_gain=1.0, low_gain=1.0/ratio; WDSP's
    /// own header comment: "1.0-30.0 should be good, could use dB
    /// 0.0-30.0dB"). Real reference default: 4.0.
    void SetDexpExpansionRatio(double ratio);
    /// Hysteresis ratio, linear 0-1 (hold_thresh = ratio * attack_thresh;
    /// WDSP's own header comment: "expose in dB, 0.0-9.9dB good, i.e.
    /// 1.000-0.320 linear"). Real reference default: 0.750.
    void SetDexpHysteresisRatio(double ratio);
    /// Attack (gate-open) threshold, linear amplitude (RMS-ish, compared
    /// directly against the detector's averaged signal magnitude).
    /// Real reference default: 0.050.
    void SetDexpAttackThreshold(double threshold);
    /// Side-channel bandpass filter (shapes only the DETECTOR's trigger
    /// signal, never the audio itself) on/off. OFF by default, matching
    /// the reference implementation's own create_dexp default.
    void SetDexpSideChannelFilterEnabled(bool enabled);
    /// Side-channel filter edges, Hz. Real reference defaults:
    /// 1000/2000Hz.
    void SetDexpSideChannelFilterEdges(double lowHz, double highHz);
    /// Output audio delay (look-ahead, compensating for RF_Delay + Xmtr
    /// upslew latency elsewhere in the real chain) on/off. ON by
    /// default, matching the reference implementation's own create_dexp default.
    void SetDexpLookAheadEnabled(bool enabled);
    /// Output audio delay, seconds. Real reference default: 0.060s
    /// (60ms).
    void SetDexpLookAheadSeconds(double seconds);
    /// Current detector peak level (post side-channel filter if enabled) -
    /// for metering/visualizing the gate's trigger signal, updated once
    /// per Process() call.
    [[nodiscard]] double GetDexpPeakSignal() const;

    /// TX mic (panel) gain - a linear scalar multiply applied at the very
    /// front of the TXA chain (WDSP's own patch-panel stage, right after
    /// DEXP and TXA's own input resampler, before the mic meter/Leveler/
    /// everything else - confirmed directly in the vendored
    /// third_party/wdsp/Source/TXA.c's own create_txa, and matches
    /// a known-good reference implementation's real MicPreamp ->
    /// SetTXAPanelGain1 call chain exactly, cross-checked against that
    /// project's real source). WDSP's own create-time default is 1.0
    /// (unity/0dB) - callers pass a LINEAR gain, not dB; convert
    /// 10^(dB/20) before calling, matching that reference implementation's
    /// own `setAudioMicGain` conversion exactly. To hard-mute (matches
    /// that reference's own "mic not in use" state), pass 0.0 - there is no
    /// separate mute flag in WDSP itself, just a gain of zero.
    void SetPanelGain1(double linearGain);

    /// PureSignal 3.0 (TX predistortion/linearization), 2026-08-14 -
    /// REOPENED, user explicitly overruled the earlier "use a specific
    /// reference implementation for this" decision (see a project note
    /// in project memory for the full history/hardware caveats). WDSP's
    /// own real `SetPSControl` - `reset`/`mancal`/`automode` are
    /// calibration-mode flags (reset clears accumulated cal state,
    /// mancal forces a manual one-shot calibration cycle vs automode's
    /// continuous adaptive tracking); `turnon` is the actual "apply
    /// correction to TX audio" master switch, separate from whether
    /// calibration is running at all. Confirmed directly in this
    /// project's own vendored third_party/wdsp/Source/calcc.c - a real
    /// WDSP module (create_calcc always runs at TXA construction,
    /// unconditionally, in TXA.c), but genuinely INERT in this app right
    /// now: WDSP's own `pscc()` correction function is never called
    /// automatically by anything inside WDSP itself - it requires the
    /// calling app to feed it real TX + time-aligned RX-feedback samples
    /// every block, and this app has no feedback-RX data path yet (see
    /// the same project-memory entry for why - blocked on hardware/
    /// protocol verification, not yet built). These setters are real,
    /// correct, and safe to call - they just have no observable effect
    /// on transmitted audio until that feedback path exists.
    void SetPureSignalControl(bool reset, bool manualCal, bool autoMode, bool turnOn);

    /// Calibration running vs frozen - WDSP's own real `SetPSRunCal`.
    /// Real construction default: on (create_calcc's own `runcal=1`).
    void SetPureSignalRunCal(bool run);

    /// Round-trip delay (seconds) between TX output and RX feedback
    /// sample arrival - WDSP's own real `SetPSLoopDelay`. Needs accurate
    /// tuning for the correlation math to lock on to the right samples;
    /// real construction default: 0.0 (uncalibrated).
    void SetPureSignalLoopDelay(double delaySeconds);

    /// Delay (seconds) after key-down before PS starts trusting feedback
    /// samples, letting TX/PA transients settle first - WDSP's own real
    /// `SetPSMoxDelay`. Real construction default: 0.1s.
    void SetPureSignalMoxDelay(double delaySeconds);

    /// Feedback ADC full-scale reference the calibration math scales
    /// against - WDSP's own real `SetPSHWPeak`. Real live reference
    /// implementation value for HermesLite specifically (both protocol 1/2, per
    /// a project note's own research into that implementation's
    /// source): 0.233 - NOT WDSP's own generic default, which is
    /// tuned for ANAN-class boards' different feedback ADC scaling.
    void SetPureSignalHwPeak(double peak);

    /// Feedback receiver sample rate (Hz) - WDSP's own real
    /// `SetPSFeedbackRate`.
    void SetPureSignalFeedbackRate(int rateHz);

    /// The rest of the WDSP 2.1.1 PureSignal contract (guide section 6.3.20), added 2026-11-07. NOTHING calls these in the app yet: they stay
    /// inert until a feedback data path exists. `pscc`: `size` I/Q pairs (interleaved I,Q doubles) of the stream that DRIVES the amplifier
    /// (txIq) and of the stream received from the amplifier output (rxIq), time-aligned, both at the feedback rate.
    void FeedPureSignal(int size, double* txIq, double* rxIq);
    /// WDSP GetPSInfo: 16 ints. [4] amplifier output feedback level, [5] completed and [7] attempted calibrations, [6] solution checks (2 = probable
    /// severe over-drive), [14] correction is being applied, [15] state-machine state.
    [[nodiscard]] std::array<int, 16> GetPureSignalInfo() const;
    /// Tells PureSignal whether the radio transmits; set false BEFORE the TXA channel is switched off (guide note).
    void SetPureSignalMox(bool transmitting);
    /// Software compensation for the delay through DAC, amplifier and ADC (guide: about 100 ns - 1 us for solid state). Returns the delay really set.
    double SetPureSignalTxDelay(double delaySeconds);
    /// Largest outbound sample magnitude measured so far (for checking the hardware peak value).
    [[nodiscard]] double GetPureSignalMaxTx() const;

    /// The AmpView data (guide 6.3.20, GetPSDisp), from the last good calibration; every vector is empty before one.
    /// `level` is the drive magnitude (0..1) of each measured point, with the gain needed there and the cos / sin of the phase there.
    /// The correction curves are the ones in use: gain against level, and phase in degrees against level.
    struct PureSignalDisplay {
        std::vector<double> level, gain, phaseCos, phaseSin;
        std::vector<double> gainCurveLevel, gainCurve, phaseCurveLevel, phaseCurveDeg;
        double phaseReferenceDeg = 0.0;   // subtract from a measured point's phase to plot it with the phase curve
    };
    [[nodiscard]] PureSignalDisplay GetPureSignalDisplay() const;
    /// Writes the correction in use to `path` (WDSP does it on its own thread, shortly after). False when the path cannot be passed on.
    bool SavePureSignalCorrection(const std::string& path);
    /// True once the file a save asked for is whole on disk (the save itself runs on WDSP's own thread).
    [[nodiscard]] static bool PureSignalCorrectionComplete(const std::string& path);
    /// Applies a saved correction and holds it. False, with nothing changed, when the file is missing or is not a good correction file.
    bool RestorePureSignalCorrection(const std::string& path);

private:
    int _channel;
    int _sampleRate;
    mutable double _cfcLiveCompDb = 0.0; // last value of GetCfcLiveCompressionDb
    int _bufferSize;
    std::vector<float> _zeroQ;

    // PostGen mode ownership, 2026-08-29 (audit finding) - SetTwoToneEnabled
    // and SetTuneToneEnabled share the same underlying WDSP PostGen
    // generator (see both methods' own header remarks: "undefined which
    // wins if both enabled"). Both of this project's own real call sites
    // (MainWindow::OnTuneToggled/OnTwoToneToggled) already guard mutual
    // exclusion via the app's own _tuning/_twoTone atomics before ever
    // calling either setter with true, so this was never actually reachable
    // through normal operation - but that guarantee lived entirely in the
    // CALLER, by convention, not enforced here. Tracked so each setter can
    // turn the other generator mode off first, matching this project's own
    // "no independent/undefined TX behavior" standing rule with real
    // enforcement instead of a header comment alone.
    enum class PostGenOwner { None, TwoTone, Tune };
    PostGenOwner _postGenOwner = PostGenOwner::None;
    // DEXP operates on WDSP's own "complex" (interleaved I/Q double pair
    // per sample) buffer format, unlike fexchange2's separate float I/Q
    // arrays - see Process()'s own remarks for the conversion. Q is
    // always fed as 0 (mono mic signal) and DEXP's pointwise gain
    // multiply keeps it at exactly 0 throughout, so only the I half is
    // ever read back out. Sized once at construction (matches _zeroQ's
    // own established pattern) rather than reallocated per Process() call.
    std::vector<double> _dexpIq;
    std::vector<float> _dexpScratch;

    // FM TX audio low cut (SetFmTxAfFilter): an 8th-order Butterworth high-pass. The two atomics are set from the GUI thread;
    // everything else belongs to ProcessInto's thread.
    void ApplyFmLowCut(std::vector<float>& audio);
    struct HighPassSection { double b0 = 1.0, b1 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0; };
    std::atomic<bool> _fmMode{false};
    std::atomic<double> _fmLowCutHz{0.0};
    double _fmLowCutBuiltHz = 0.0;
    std::array<HighPassSection, 4> _fmLowCut{};

    // TX DC block, 2026-08-23 - real bug found and fixed on real hardware:
    // user reported a persistent carrier-frequency spike on the TX
    // spectrum display that did NOT shrink with mic gain (even at -20dB),
    // ruling out real speech content as the cause - the classic signature
    // of a DC bias in the raw mic signal (WasapiCapture's own real code
    // confirmed to pass raw captured samples straight through with no DC
    // removal at all, see wasapi_capture.cpp) getting up-converted by the
    // SSB generator into a residual carrier. Confirmed via direct A/B
    // against the user's own live reference implementation (clean, no spike, and it was
    // NOT running PureSignal - ruling out WDSP's PureSignal-specific
    // iqc.c/calcc.c correction as the needed fix, a much larger, already-
    // separately-deferred project). Standard one-pole DC-blocking highpass
    // (y[n] = x[n] - x[n-1] + R*y[n-1], R=0.9975 gives a sub-10Hz cutoff
    // at this app's real 48kHz TX rate) applied to the raw mic signal
    // before DEXP/fexchange2 ever see it - removes only true near-0Hz
    // content, does not touch anything in the real voice passband, so it
    // should not be audible at all (matches the user's own "transmit
    // audio is perfect" confirmation - this targets a purely inaudible DC
    // component the ear can't hear but a spectrum display can see).
    float _dcBlockPrevIn = 0.0f;
    float _dcBlockPrevOut = 0.0f;
};

} // namespace hl2::wdsp
