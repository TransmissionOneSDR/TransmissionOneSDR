#pragma once

#include <vector>

// MIDI controller support, 2026-08-28 (user: "the complete control set that
// thetis offers is needed on this app" - a reference implementation's real
// "Midi2Cat" feature, confirmed by reading its actual source). This enum +
// MidiCommandInfo table is this app's own equivalent of that reference's
// `CatCmd` enum decorated with `[CatCommandAttribute("name", ControlType)]`
// (244 entries there) - same "declare once, drive both dispatch and the
// mapping-table UI from it" shape, just native C++ instead of C#
// attributes. Deliberately NOT routed through this app's own
// TciServer/CAT-protocol machinery at all - an earlier same-day attempt to
// bridge real MIDI hardware through TCI didn't work for the user, and
// that reference implementation's own Midi2Cat doesn't need an external
// CAT port either (it dispatches to its OWN internal CATParser/
// CATCommands classes purely as an in-process command bus) - see
// MidiController's own remarks for where the dispatch actually happens
// (MainWindow::OnMidiCommandTriggered).
//
// Scoped to commands with a REAL existing equivalent in this app right
// now (per the user's own explicit choice: map what exists, don't build
// new radio features as a side effect of adding MIDI support) - CW-keyer
// commands (the reference's own CWX Key/CWX PTT) are deliberately excluded
// per this project's standing "no CW keyer" decision. VFO memory store and
// APF filter-type variants (both once listed here as backlog) were closed
// by the "full breadth" pass below (VfoFavoriteStore/Recall/Clear;
// MultiPeakToggle/MarkFreqAdjust/SpaceFreqAdjust/BandwidthAdjust/
// CwApfModeToggle) - reconciled 2026-09-27, see that pass's own remarks
// for the current, accurate backlog (RF Gain/Preamp, Mute, Record,
// Diversity, CTUN, VFO Lock, NR Threshold, WNB, XIT, VFO A/B swap, zoom
// presets - re-checked 2026-09-27, still no real app equivalent for any
// of them, so still correctly unmapped, not an oversight).
namespace hl2::midi {

/// How a physical control's MIDI messages should be interpreted - matches
/// a known-good reference implementation's own three-way ControlType split
/// (Button/Knob_or_Slider/Wheel) exactly, since that taxonomy already
/// covers every real physical MIDI control shape a knob/fader/button/
/// endless-encoder controller can send.
enum class MidiControlType {
    /// A momentary press or toggle switch - Note On/Off, or a CC that only
    /// ever sends 0/127. Dispatched once per press (or per on-transition
    /// for a toggle-style command), not per raw message.
    Button,
    /// An absolute-position knob or fader - CC value 0-127 (or a 14-bit
    /// pair) mapped linearly onto MidiCommandInfo::rangeMin..rangeMax.
    AbsoluteKnob,
    /// An endless/relative encoder - each tick sends a small relative
    /// delta (+1/-1 style), not an absolute position. Matches the
    /// reference implementation's own "Wheel" type (VFO tuning, TX/RX
    /// filter wheel adjust).
    RelativeWheel,
};

/// One MIDI-mappable action. Deliberately covers only what already has a
/// real, reachable entry point in MainWindow (an existing `Touch*`
/// forwarder, or a new one-line forwarder added alongside them) - see
/// this app's own MIDI implementation plan/memory for the exact
/// MainWindow method each id maps to.
enum class MidiCommandId {
    // RX Tuning / VFO / Split / RIT
    VfoTuneStep,
    RxModeSelect,
    BandSelect,
    TuneStepSelect,
    RitToggle,
    RitOffsetAdjust,
    SplitToggle,
    QuickSplit,
    VfoSyncToggle,

    // AGC / Squelch / Filter / Noise
    AgcModeSelect,
    RxFilterWidthAdjust,
    SquelchToggle,
    SquelchThresholdAdjust,
    Nb1Toggle,
    Nb2Toggle,
    NoiseReductionToggle,
    StepAttenuateToggle,
    StepAttenuateLevelAdjust,
    NotchAddAtCursor,
    NotchDeleteSelected,
    MnfToggle,

    // Volume
    Rx1VolumeAdjust,
    Rx2VolumeAdjust,

    // PTT / TX basics
    PttToggle,
    TuneToggle,
    TxPowerAdjust,
    TxModeSelect,

    // TX chain (enable + primary knob only, this pass)
    MicGainAdjust,
    LevelerToggle,
    LevelerTopAdjust,
    CompressorToggle,
    CompressorGainAdjust,
    PhaseRotatorToggle,
    CfcToggle,
    DexpToggle,
    PureSignalToggle,

    // Memory
    VfoFavoriteRecall,

    // Hardware panels (whole-panel connect only, not per-port)
    AntennaSwitchConnectToggle,
    AmplifierConnectToggle,

    // Added 2026-08-28 importing a real Loupedeck CT Midi2Cat mapping
    // file (thetis_loupedeck_ct.m2c, the real filename this was imported
    // from) - see MidiImport's own top-of-file remarks. Same "map what
    // exists, one small forwarder per command" convention as everything
    // above, just discovered via a real mapping file's coverage instead
    // of the reference implementation's own CatCmd list directly.
    AgcToggle,                // Off <-> Medium, since this app's AGC combo has no separate on/off flag
    BandStepUp,
    BandStepDown,
    ModeStepUp,
    ModeStepDown,
    FilterWidthStepNarrow,
    FilterWidthStepWide,
    RxFilterWidthWheelAdjust, // relative-wheel twin of RxFilterWidthAdjust, for a real wheel/dial control
    RitOffsetWheelAdjust,     // relative-wheel twin of RitOffsetAdjust
    Vfo2TuneStep,             // RX2 twin of VfoTuneStep
    CopyVfoAtoB,
    CopyVfoBtoA,
    VoxToggle,
    RadioConnectToggle,
    RxModeSelectDirect,       // one physical button = one specific mode, unlike RxModeSelect's knob sweep
    BandSelectDirect,         // one physical button = one specific band
    AgcModeSelectDirect,      // one physical button = one specific AGC mode
    SnbToggle,                // Spectral Noise Blanker on/off (_snbCheck) - real, separate from Nb1/Nb2
    AnfToggle,                // Automatic Notch Filter on/off (_notchFilterCheck) - real, separate from Mnf

    // Added 2026-08-28, "full breadth" follow-up pass: TX-chain and RX-DSP
    // secondary controls that were skipped in the first two passes (only
    // each feature's on/off + primary knob was wired then) plus hardware-
    // panel per-port/per-band granularity and VFO-favorite *store* (only
    // *recall* existed). Same "map what already has a real widget, one-
    // line forwarder" rule as everything above - see this app's own MIDI
    // project memory for the survey that confirmed each of these against
    // the real widget declarations (main_window.hpp/settings_window.cpp)
    // before adding it here. Explicitly NOT covering the backlog this
    // memory already lists as having no real app equivalent at all (RF
    // Gain/Preamp, Mute, Record, Diversity, CTUN, VFO Lock, NR Threshold,
    // WNB, XIT, VFO A/B swap, zoom presets) - building those would be a
    // new radio feature, not a MIDI wiring pass.
    AlcDecayAdjust,
    AlcMaxGainAdjust,
    AlcAttackAdjust,
    AlcHangAdjust,
    VoxThresholdAdjust,
    VoxHangAdjust,
    TxBandpassWindowSelect,
    TxEqToggle,
    TxEqPreampAdjust,
    TxEqBandGainAdjust,       // parameterized: parameter = band index 0-9 (_txEqGainSpins)
    RxEqToggle,
    RxEqPreampAdjust,
    RxEqBandGainAdjust,       // parameterized: parameter = band index 0-9 (_rxEqGainSpins)
    BinauralToggle,
    MultiPeakToggle,
    MultiPeakMarkFreqAdjust,
    MultiPeakSpaceFreqAdjust,
    MultiPeakBandwidthAdjust,
    MultiPeakCwApfModeToggle,
    CtcssEncodeToggle,        // TX CTCSS tone encode (_ctcssCheck) - distinct from RX CTCSS decode below
    CtcssEncodeFreqAdjust,
    CtcssDecodeToggle,        // RX CTCSS tone squelch/decode (_ctcssToneFilterEnabledCheck)
    CtcssDecodeFreqAdjust,
    FmSquelchToggle,
    FmSquelchThresholdAdjust,
    AntennaPortSelectDirect,  // parameterized: parameter = antenna port index (dynamic count, drives AntennaSwitchController directly)
    AmplifierBandSelectDirect,// parameterized: parameter = band 1-9 (160m..10m), drives JumaController directly
    VfoFavoriteStore,         // parameterized: parameter = slot number - store-to-slot counterpart of VfoFavoriteRecall
    VfoFavoriteClear,         // parameterized: parameter = slot number
    Rx1SpectrumZoomAdjust,
    Rx2SpectrumZoomAdjust,

    // A control that does nothing here: either not given a command yet, or (MidiMapping::thetisId > 0) given a
    // Thetis command this app has no feature for. The row is kept so it can be changed, or exported again.
    NotMapped,

    // Added 2026-11-27 (MIDI the way Thetis does it): the Thetis commands this app already has a control for.
    // The numbers are saved in the settings, so new ids only ever go on the end.
    RitClear,
    VfoSwap,
    TuneStepUp,
    TuneStepDown,
    VfoAUp100k,
    VfoADown100k,
    VfoBUp100k,
    VfoBDown100k,
    Rx2Enable,
    Rx2BandStepUp,
    Rx2BandStepDown,
    Rx2BandSelectDirect,
    Rx2ModeStepUp,
    Rx2ModeStepDown,
    Rx2ModeSelectDirect,
    Rx2FilterWider,
    Rx2FilterNarrower,
    Rx2AgcModeUp,
    Rx2AgcModeDown,
    Rx2NoiseReductionToggle,
    Rx2SpectralNrToggle,
    Rx2SnbToggle,
    Rx2AnfToggle,
    Rx2SquelchToggle,
    Rx2AutoAgcToggle,
    SpectralNrToggle,
    NeuralNrToggle,
    AutoAgcToggle,
    AgcModeUp,
    AgcModeDown,
    ZoomIn,
    ZoomOut,
    PanCentre,
    TxMonitorToggle,
    TwoToneToggle,
    VacToggle,
    Vac2Toggle,
    WheelStepsUp,
    WheelStepsDown,
    WheelStepsToggle,
    WheelSwapVfo,
    IfShiftKnob,
    AgcThresholdKnob,
    Rx2AgcThresholdKnob,
    Rx2AgcModeKnob,
    Rx2SquelchKnob,
    Rx2BalanceKnob,
    PanKnob,
    DexpThresholdKnob,
    TxMonitorLevelKnob,
    TunePowerKnob,
    CwSpeedKnob,
    VacRxGainKnob,
    VacTxGainKnob,
    Vac2RxGainKnob,
    Vac2TxGainKnob,
    Rx1VolumeWheel,
    Rx2VolumeWheel,
    TxPowerWheel,
    AgcThresholdWheel,
    Rx2AgcThresholdWheel,
    ZoomWheel,
    PanWheel,
    CwSpeedWheel,

    // 2026-11-30: running the amplifier and antenna switch from buttons.
    AmpOperateToggle,
    AmpGainSelectDirect,      // parameterized: parameter = gain 1-4
    AmpBandUp,
    AmpBandDown,
    AmpClearAlarms,
    AntennaAutoToggle,
    AntennaNext,
    AntennaPrevious,

    // 2026-11-30: rotator, receive recording, instant replay and voice keyer.
    RotatorStop,
    RotatorTurnRight,         // parameterized: parameter = degrees per press (0 = 10)
    RotatorTurnLeft,          // parameterized: parameter = degrees per press (0 = 10)
    RotatorGoHeading,         // parameterized: parameter = heading 0-359
    RecordToggle,
    ReplayRecent,             // parameterized: parameter = seconds (0 = 30)
    ReplayStopNow,
    VoiceKeyerPlay,           // parameterized: parameter = clip number from 1. TRANSMITS
    VoiceKeyerStop,
    RxMuteToggle,             // RX1 volume to nothing and back, as voice control's Mute does
};

struct MidiCommandInfo {
    MidiCommandId id;
    const char* category;
    const char* displayName;
    MidiControlType type;
    /// AbsoluteKnob only - the app-side range a 0-127 CC value maps onto.
    /// Ignored for Button/RelativeWheel.
    double rangeMin = 0.0;
    double rangeMax = 0.0;
    /// RelativeWheel only - the app-side delta applied per encoder tick
    /// (e.g. "1" for VfoTuneStep, meaning +-1 tuning step per tick).
    double wheelStep = 1.0;
    /// True for commands that need a per-mapping integer parameter (e.g.
    /// VfoFavoriteRecall's slot number) - the mapping-table UI shows a
    /// parameter spin box only when this is true.
    bool isParameterized = false;
};

/// The full command catalog, in stable declaration order - drives both
/// MainWindow::OnMidiCommandTriggered's dispatch switch and the Settings
/// window's MIDI tab command picker.
const std::vector<MidiCommandInfo>& AllMidiCommands();

/// Looks up one entry by id - used by the mapping-table UI to render a
/// mapping row's display name/category without a linear search at every
/// call site.
const MidiCommandInfo& GetMidiCommandInfo(MidiCommandId id);

} // namespace hl2::midi
