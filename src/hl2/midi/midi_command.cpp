#include "hl2/midi/midi_command.hpp"

#include <stdexcept>

namespace hl2::midi {

namespace {
// Ranges below are taken directly from the real widget setRange() calls
// they'll drive (main_window.cpp/receiver_panel.cpp/settings_window.cpp),
// not guessed - see this file's own commit for the exact grep used to
// confirm each one. Button/RelativeWheel entries leave range at the
// header's own {0,0} default since it's unused for those types.
constexpr double kButtonMin = 0.0;
constexpr double kButtonMax = 0.0;

const std::vector<MidiCommandInfo>& BuildTable() {
    static const std::vector<MidiCommandInfo> table = {
        // RX Tuning / VFO / Split / RIT
        {MidiCommandId::VfoTuneStep, "RX Tuning", "VFO Tune Step", MidiControlType::RelativeWheel, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::RxModeSelect, "RX Tuning", "RX Mode Select", MidiControlType::AbsoluteKnob, 0.0, 12.0, 1.0, false},
        {MidiCommandId::BandSelect, "RX Tuning", "Band Select", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::TuneStepSelect, "RX Tuning", "Tuning Step Select", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::RitToggle, "RX Tuning", "RIT On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::RitOffsetAdjust, "RX Tuning", "RIT Offset", MidiControlType::AbsoluteKnob, -9999.0, 9999.0, 1.0, false},
        {MidiCommandId::SplitToggle, "RX Tuning", "Split On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::QuickSplit, "RX Tuning", "Quick Split", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::VfoSyncToggle, "RX Tuning", "VFO Sync (RX1<->RX2)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},

        // AGC / Squelch / Filter / Noise
        {MidiCommandId::AgcModeSelect, "AGC/Filter", "AGC Mode Select", MidiControlType::AbsoluteKnob, 0.0, 5.0, 1.0, false},
        {MidiCommandId::RxFilterWidthAdjust, "AGC/Filter", "RX Filter Width", MidiControlType::AbsoluteKnob, 100.0, 10'000.0, 1.0, false},
        {MidiCommandId::SquelchToggle, "AGC/Filter", "Squelch On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::SquelchThresholdAdjust, "AGC/Filter", "Squelch Threshold", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::Nb1Toggle, "AGC/Filter", "Noise Blanker 1 On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Nb2Toggle, "AGC/Filter", "Noise Blanker 2 On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::NoiseReductionToggle, "AGC/Filter", "Noise Reduction On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::StepAttenuateToggle, "AGC/Filter", "Step Attenuator On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::StepAttenuateLevelAdjust, "AGC/Filter", "Step Attenuator Level", MidiControlType::AbsoluteKnob, -28.0, 31.0, 1.0, false},
        {MidiCommandId::NotchAddAtCursor, "AGC/Filter", "Add Notch At Cursor", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::NotchDeleteSelected, "AGC/Filter", "Delete Selected Notch", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::MnfToggle, "AGC/Filter", "Manual Notch Filter On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},

        // Volume
        {MidiCommandId::Rx1VolumeAdjust, "Volume", "RX1 Volume", MidiControlType::AbsoluteKnob, 0.0, 100.0, 1.0, false},
        {MidiCommandId::Rx2VolumeAdjust, "Volume", "RX2 Volume", MidiControlType::AbsoluteKnob, 0.0, 100.0, 1.0, false},

        // PTT / TX basics
        {MidiCommandId::PttToggle, "PTT/TX", "PTT On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::TuneToggle, "PTT/TX", "TUNE On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::TxPowerAdjust, "PTT/TX", "TX Power", MidiControlType::AbsoluteKnob, 0.0, 100.0, 1.0, false},
        {MidiCommandId::TxModeSelect, "PTT/TX", "TX Mode Select", MidiControlType::AbsoluteKnob, 0.0, 12.0, 1.0, false},

        // TX chain
        {MidiCommandId::MicGainAdjust, "TX Chain", "Mic Gain", MidiControlType::AbsoluteKnob, -20.0, 40.0, 1.0, false},
        {MidiCommandId::LevelerToggle, "TX Chain", "Leveler On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::LevelerTopAdjust, "TX Chain", "Leveler Top", MidiControlType::AbsoluteKnob, 0.0, 20.0, 1.0, false},
        {MidiCommandId::CompressorToggle, "TX Chain", "Compressor On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::CompressorGainAdjust, "TX Chain", "Compressor Gain", MidiControlType::AbsoluteKnob, 0.0, 20.0, 1.0, false},
        {MidiCommandId::PhaseRotatorToggle, "TX Chain", "Phase Rotator On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::CfcToggle, "TX Chain", "CFC On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::DexpToggle, "TX Chain", "DEXP On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::PureSignalToggle, "TX Chain", "PureSignal On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},

        // Memory
        {MidiCommandId::VfoFavoriteRecall, "Memory", "Recall VFO Favorite", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},

        // Hardware panels
        {MidiCommandId::AntennaSwitchConnectToggle, "Hardware", "Antenna Switch Connect", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AmplifierConnectToggle, "Hardware", "Amplifier Connect", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},

        // Added importing thetis_loupedeck_ct.m2c, 2026-08-28
        {MidiCommandId::AgcToggle, "RX Tuning", "AGC On/Off (Off<->Medium)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::BandStepUp, "RX Tuning", "Band Step Up", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::BandStepDown, "RX Tuning", "Band Step Down", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::ModeStepUp, "RX Tuning", "Mode Step Up", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::ModeStepDown, "RX Tuning", "Mode Step Down", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::FilterWidthStepNarrow, "AGC/Filter", "Filter Width Step Narrow", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::FilterWidthStepWide, "AGC/Filter", "Filter Width Step Wide", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::RxFilterWidthWheelAdjust, "AGC/Filter", "RX Filter Width (wheel)", MidiControlType::RelativeWheel, kButtonMin, kButtonMax, 50.0, false},
        {MidiCommandId::RitOffsetWheelAdjust, "RX Tuning", "RIT Offset (wheel)", MidiControlType::RelativeWheel, kButtonMin, kButtonMax, 10.0, false},
        {MidiCommandId::Vfo2TuneStep, "RX Tuning", "RX2 VFO Tune Step", MidiControlType::RelativeWheel, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::CopyVfoAtoB, "RX Tuning", "Copy VFO A Freq to B", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::CopyVfoBtoA, "RX Tuning", "Copy VFO B Freq to A", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::VoxToggle, "PTT/TX", "VOX On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::RadioConnectToggle, "Hardware", "Radio Connect/Disconnect", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::RxModeSelectDirect, "RX Tuning", "RX Mode Select (direct)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::BandSelectDirect, "RX Tuning", "Band Select (direct)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::AgcModeSelectDirect, "RX Tuning", "AGC Mode Select (direct)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::SnbToggle, "AGC/Filter", "Spectral Noise Blanker On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AnfToggle, "AGC/Filter", "Auto Notch Filter On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},

        // Added 2026-08-28, "full breadth" follow-up pass - see this id's
        // own remarks in midi_command.hpp. Ranges taken directly from each
        // real widget's setRange() call (settings_window.cpp), same rule
        // as every entry above.
        {MidiCommandId::AlcDecayAdjust, "TX Chain", "ALC Decay", MidiControlType::AbsoluteKnob, 1.0, 2000.0, 1.0, false},
        {MidiCommandId::AlcMaxGainAdjust, "TX Chain", "ALC Max Gain", MidiControlType::AbsoluteKnob, 0.0, 20.0, 1.0, false},
        {MidiCommandId::AlcAttackAdjust, "TX Chain", "ALC Attack", MidiControlType::AbsoluteKnob, 0.0, 100.0, 1.0, false},
        {MidiCommandId::AlcHangAdjust, "TX Chain", "ALC Hang", MidiControlType::AbsoluteKnob, 0.0, 2000.0, 1.0, false},
        {MidiCommandId::VoxThresholdAdjust, "TX Chain", "VOX Threshold", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::VoxHangAdjust, "TX Chain", "VOX Hang Delay", MidiControlType::AbsoluteKnob, 100.0, 3000.0, 1.0, false},
        {MidiCommandId::TxBandpassWindowSelect, "TX Chain", "TX Bandpass Window", MidiControlType::AbsoluteKnob, 0.0, 4.0, 1.0, false},
        {MidiCommandId::TxEqToggle, "TX Chain", "TX EQ On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::TxEqPreampAdjust, "TX Chain", "TX EQ Preamp", MidiControlType::AbsoluteKnob, -20.0, 20.0, 1.0, false},
        {MidiCommandId::TxEqBandGainAdjust, "TX Chain", "TX EQ Band Gain", MidiControlType::AbsoluteKnob, -20.0, 20.0, 1.0, true},
        {MidiCommandId::RxEqToggle, "AGC/Filter", "RX EQ On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::RxEqPreampAdjust, "AGC/Filter", "RX EQ Preamp", MidiControlType::AbsoluteKnob, -20.0, 20.0, 1.0, false},
        {MidiCommandId::RxEqBandGainAdjust, "AGC/Filter", "RX EQ Band Gain", MidiControlType::AbsoluteKnob, -20.0, 20.0, 1.0, true},
        {MidiCommandId::BinauralToggle, "AGC/Filter", "Binaural On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::MultiPeakToggle, "AGC/Filter", "Multi-Peak Filter On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::MultiPeakMarkFreqAdjust, "AGC/Filter", "Multi-Peak Mark Freq", MidiControlType::AbsoluteKnob, 300.0, 4000.0, 1.0, false},
        {MidiCommandId::MultiPeakSpaceFreqAdjust, "AGC/Filter", "Multi-Peak Space Freq", MidiControlType::AbsoluteKnob, 300.0, 4000.0, 1.0, false},
        {MidiCommandId::MultiPeakBandwidthAdjust, "AGC/Filter", "Multi-Peak Bandwidth", MidiControlType::AbsoluteKnob, 10.0, 500.0, 1.0, false},
        {MidiCommandId::MultiPeakCwApfModeToggle, "AGC/Filter", "Multi-Peak CW APF Mode On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::CtcssEncodeToggle, "PTT/TX", "CTCSS Encode On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::CtcssEncodeFreqAdjust, "PTT/TX", "CTCSS Encode Tone", MidiControlType::AbsoluteKnob, 60.0, 260.0, 1.0, false},
        {MidiCommandId::CtcssDecodeToggle, "AGC/Filter", "CTCSS Decode On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::CtcssDecodeFreqAdjust, "AGC/Filter", "CTCSS Decode Tone", MidiControlType::AbsoluteKnob, 60.0, 260.0, 1.0, false},
        {MidiCommandId::FmSquelchToggle, "AGC/Filter", "FM Squelch On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::FmSquelchThresholdAdjust, "AGC/Filter", "FM Squelch Threshold", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::AntennaPortSelectDirect, "Hardware", "Antenna Port Select (direct)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::AmplifierBandSelectDirect, "Hardware", "Amplifier Band Select (direct)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::VfoFavoriteStore, "Memory", "Store VFO Favorite", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::VfoFavoriteClear, "Memory", "Clear VFO Favorite", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::Rx1SpectrumZoomAdjust, "Display", "RX1 Spectrum Zoom", MidiControlType::AbsoluteKnob, 0.0, 100.0, 1.0, false},
        {MidiCommandId::Rx2SpectrumZoomAdjust, "Display", "RX2 Spectrum Zoom", MidiControlType::AbsoluteKnob, 0.0, 100.0, 1.0, false},
        {MidiCommandId::NotMapped, "", "Not set", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::RitClear, "RX Tuning", "RIT Clear", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::VfoSwap, "RX Tuning", "Swap VFO A and B", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::TuneStepUp, "RX Tuning", "Tuning Step Up", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::TuneStepDown, "RX Tuning", "Tuning Step Down", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::VfoAUp100k, "RX Tuning", "VFO A Up 100 kHz", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::VfoADown100k, "RX Tuning", "VFO A Down 100 kHz", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::VfoBUp100k, "RX Tuning", "VFO B Up 100 kHz", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::VfoBDown100k, "RX Tuning", "VFO B Down 100 kHz", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2Enable, "RX2", "RX2 On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2BandStepUp, "RX2", "RX2 Band Up", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2BandStepDown, "RX2", "RX2 Band Down", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2BandSelectDirect, "RX2", "RX2 Band Select (direct)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::Rx2ModeStepUp, "RX2", "RX2 Mode Next", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2ModeStepDown, "RX2", "RX2 Mode Previous", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2ModeSelectDirect, "RX2", "RX2 Mode Select (direct)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::Rx2FilterWider, "RX2", "RX2 Filter Wider", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2FilterNarrower, "RX2", "RX2 Filter Narrower", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2AgcModeUp, "RX2", "RX2 AGC Mode Up", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2AgcModeDown, "RX2", "RX2 AGC Mode Down", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2NoiseReductionToggle, "RX2", "RX2 Noise Reduction On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2SpectralNrToggle, "RX2", "RX2 Noise Reduction 2 On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2SnbToggle, "RX2", "RX2 Spectral Noise Blanker On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2AnfToggle, "RX2", "RX2 Auto Notch On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2SquelchToggle, "RX2", "RX2 Squelch On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2AutoAgcToggle, "RX2", "RX2 Auto AGC On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::SpectralNrToggle, "AGC/Filter", "Noise Reduction 2 On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::NeuralNrToggle, "AGC/Filter", "Neural Noise Reduction On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AutoAgcToggle, "AGC/Filter", "Auto AGC On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AgcModeUp, "AGC/Filter", "AGC Mode Up", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AgcModeDown, "AGC/Filter", "AGC Mode Down", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::ZoomIn, "Display", "Spectrum Zoom In", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::ZoomOut, "Display", "Spectrum Zoom Out", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::PanCentre, "Display", "Spectrum Pan Centre", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::TxMonitorToggle, "PTT/TX", "TX Monitor On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::TwoToneToggle, "PTT/TX", "Two-Tone Test On/Off (transmits)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::VacToggle, "Audio", "VAC On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Vac2Toggle, "Audio", "VAC 2 On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::WheelStepsUp, "MIDI", "More Wheel Movement per Tuning Step", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::WheelStepsDown, "MIDI", "Less Wheel Movement per Tuning Step", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::WheelStepsToggle, "MIDI", "VFO Wheel Sensitivity High/Low", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::WheelSwapVfo, "MIDI", "Swap VFO Wheels (A/B)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::IfShiftKnob, "AGC/Filter", "Filter Shift", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::AgcThresholdKnob, "AGC/Filter", "AGC Level", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::Rx2AgcThresholdKnob, "RX2", "RX2 AGC Level", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::Rx2AgcModeKnob, "RX2", "RX2 AGC Mode", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::Rx2SquelchKnob, "RX2", "RX2 Squelch Level", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::Rx2BalanceKnob, "RX2", "RX2 Stereo Balance", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::PanKnob, "Display", "Spectrum Pan", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::DexpThresholdKnob, "TX Chain", "DEXP Threshold", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::TxMonitorLevelKnob, "PTT/TX", "TX Monitor Level", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::TunePowerKnob, "PTT/TX", "TUNE Power", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::CwSpeedKnob, "PTT/TX", "CW Send Speed", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::VacRxGainKnob, "Audio", "VAC RX Gain", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::VacTxGainKnob, "Audio", "VAC TX Gain", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::Vac2RxGainKnob, "Audio", "VAC 2 RX Gain", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::Vac2TxGainKnob, "Audio", "VAC 2 TX Gain", MidiControlType::AbsoluteKnob, 0.0, 1.0, 1.0, false},
        {MidiCommandId::Rx1VolumeWheel, "Volume", "RX1 Volume (wheel)", MidiControlType::RelativeWheel, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2VolumeWheel, "Volume", "RX2 Volume (wheel)", MidiControlType::RelativeWheel, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::TxPowerWheel, "PTT/TX", "TX Power (wheel)", MidiControlType::RelativeWheel, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AgcThresholdWheel, "AGC/Filter", "AGC Level (wheel)", MidiControlType::RelativeWheel, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::Rx2AgcThresholdWheel, "RX2", "RX2 AGC Level (wheel)", MidiControlType::RelativeWheel, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::ZoomWheel, "Display", "Spectrum Zoom (wheel)", MidiControlType::RelativeWheel, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::PanWheel, "Display", "Spectrum Pan (wheel)", MidiControlType::RelativeWheel, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::CwSpeedWheel, "PTT/TX", "CW Send Speed (wheel)", MidiControlType::RelativeWheel, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AmpOperateToggle, "Hardware", "Amplifier Operate/Standby", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AmpGainSelectDirect, "Hardware", "Amplifier Gain Select (direct)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::AmpBandUp, "Hardware", "Amplifier Band Up", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AmpBandDown, "Hardware", "Amplifier Band Down", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AmpClearAlarms, "Hardware", "Amplifier Clear Alarms", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AntennaAutoToggle, "Hardware", "Antenna Switch Auto/Manual", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AntennaNext, "Hardware", "Antenna Next", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::AntennaPrevious, "Hardware", "Antenna Previous", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::RotatorStop, "Rotator", "Rotator Stop", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::RotatorTurnRight, "Rotator", "Rotator Turn Right (step)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::RotatorTurnLeft, "Rotator", "Rotator Turn Left (step)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::RotatorGoHeading, "Rotator", "Rotator Go to Heading (preset)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::RecordToggle, "Recording", "Receive Recording Start/Stop", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::ReplayRecent, "Recording", "Instant Replay", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::ReplayStopNow, "Recording", "Instant Replay Stop", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::VoiceKeyerPlay, "Voice Keyer", "Voice Keyer Play Clip (transmits)", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, true},
        {MidiCommandId::VoiceKeyerStop, "Voice Keyer", "Voice Keyer Stop", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
        {MidiCommandId::RxMuteToggle, "Volume", "RX1 Mute On/Off", MidiControlType::Button, kButtonMin, kButtonMax, 1.0, false},
    };
    return table;
}
} // namespace

const std::vector<MidiCommandInfo>& AllMidiCommands() {
    return BuildTable();
}

const MidiCommandInfo& GetMidiCommandInfo(MidiCommandId id) {
    for (const auto& info : AllMidiCommands()) {
        if (info.id == id) return info;
    }
    throw std::out_of_range("GetMidiCommandInfo: unknown MidiCommandId");
}

} // namespace hl2::midi
