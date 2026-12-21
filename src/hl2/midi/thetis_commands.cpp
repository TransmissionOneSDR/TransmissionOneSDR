#include "hl2/midi/thetis_commands.hpp"

#include <cstring>

#include "hl2/wdsp/wdsp_channel.hpp"

namespace hl2::midi {

namespace {
using hl2::wdsp::RxMode;
} // namespace

// Thetis's command numbers, names and control types (1 = button, 4 = knob or slider, 5 = wheel), read from the command list of
// an installed Thetis (Midi2Cat.dll), so an imported or exported .m2c file means the same thing in both programs.
const std::vector<ThetisCommand>& ThetisCommands() {
    static const std::vector<ThetisCommand> commands = {
        {1, "VfoAtoB", "VfoA To B", MidiControlType::Button},
        {2, "VfoBtoA", "VfoB To A", MidiControlType::Button},
        {3, "VfoSwap", "Vfo Swap", MidiControlType::Button},
        {4, "SplitOnOff", "Split On Off", MidiControlType::Button},
        {5, "ZeroBeatPress", "Zero Beat", MidiControlType::Button},
        {6, "RitOnOff", "Rit On Off", MidiControlType::Button},
        {7, "XitOnOff", "Xit On Off", MidiControlType::Button},
        {8, "RIT_clear", "RIT Clear", MidiControlType::Button},
        {9, "XIT_clear", "XIT Clear", MidiControlType::Button},
        {10, "MultiRxOnOff", "Multi Rx On Off", MidiControlType::Button},
        {11, "VfoSyncOnOff", "Vfo Sync On Off", MidiControlType::Button},
        {12, "LockVFOOnOff", "Toggle VFO Lock - A,both,off", MidiControlType::Button},
        {13, "MOXOnOff", "MOX On Off", MidiControlType::Button},
        {14, "VOXOnOff", "VOX On Off", MidiControlType::Button},
        {15, "MuteOnOff", "Mute On Off", MidiControlType::Button},
        {16, "Rx1NoiseBlanker1OnOff", "Rx1 Noise Blanker1 On Off", MidiControlType::Button},
        {17, "Rx1Noiseblanker2OnOff", "Rx1 Noise Blanker2 On Off", MidiControlType::Button},
        {18, "AutoNotchOnOff", "Auto Notch On Off", MidiControlType::Button},
        {19, "NoiseReductionOnOff", "Noise Reduction 1 On Off", MidiControlType::Button},
        {20, "NoiseReduction2OnOff", "Noise Reduction 2 On Off", MidiControlType::Button},
        {113, "NoiseReduction3OnOff", "Noise Reduction 3 On Off", MidiControlType::Button},
        {114, "NoiseReduction4OnOff", "Noise Reduction 4 On Off", MidiControlType::Button},
        {115, "NoiseReduction4Amount", "Noise Reduction 4 Amount", MidiControlType::AbsoluteKnob},
        {21, "BinauralOnOff", "Binaural On Off", MidiControlType::Button},
        {22, "Rx1FilterWider", "Rx1 Filter Wider", MidiControlType::Button},
        {23, "Rx1FilterNarrower", "Rx1 Filter Narrower", MidiControlType::Button},
        {24, "Rx1ModeNext", "Rx1 Mode Next", MidiControlType::Button},
        {25, "Rx1ModePrev", "Rx1 Mode Prev", MidiControlType::Button},
        {26, "TuningStepUp", "Tuning Step Up", MidiControlType::Button},
        {27, "TuningStepDown", "Tuning Step Down", MidiControlType::Button},
        {28, "BandUp", "Band Up", MidiControlType::Button},
        {29, "BandDown", "Band Down", MidiControlType::Button},
        {30, "StartOnOff", "Start On Off", MidiControlType::Button},
        {31, "TunerOnOff", "Tuner On Off", MidiControlType::Button},
        {32, "CompanderOnOff", "Compander On Off", MidiControlType::Button},
        {33, "StereoDiversityOnOff", "Stereo Diversity On Off", MidiControlType::Button},
        {34, "DEXPOnOff", "DEXP On Off", MidiControlType::Button},
        {35, "RX2OnOff", "RX2 On Off", MidiControlType::Button},
        {36, "Rx2PreAmpOnOff", "Rx2 Pre Amp On Off", MidiControlType::Button},
        {37, "Rx2NoiseBlanker1OnOff", "Rx2 Noise Blanker1 On Off", MidiControlType::Button},
        {38, "Rx2Noiseblanker2OnOff", "Rx2 Noise Blanker2 On Off", MidiControlType::Button},
        {39, "Rx2BandUp", "Rx2 Band Up", MidiControlType::Button},
        {40, "Rx2BandDown", "Rx2 Band Down", MidiControlType::Button},
        {41, "RXEQOnOff", "RX EQ On Off", MidiControlType::Button},
        {42, "TXEQOnOff", "TX EQ On Off", MidiControlType::Button},
        {43, "SquelchOnOff", "Squelch On Off", MidiControlType::Button},
        {44, "SpectralNoiseBlankerOnOff", "Spectral Noise Blanker On Off", MidiControlType::Button},
        {45, "AGCModeUp", "AGC Mode Up", MidiControlType::Button},
        {46, "AGCModeDown", "AGC Mode Down", MidiControlType::Button},
        {47, "SpectralNoiseBlankerRx2OnOff", "Rx2 Spectral Noise Blanker On Off", MidiControlType::Button},
        {48, "DisplayAverage", "Display Average", MidiControlType::Button},
        {49, "DisplayPeak", "Display Peak", MidiControlType::Button},
        {50, "DisplayTxFilter", "Display Tx Filter", MidiControlType::Button},
        {51, "DisplayModeNext", "Display Mode Next", MidiControlType::Button},
        {52, "DisplayModePrev", "Display Mode Prev", MidiControlType::Button},
        {53, "ZoomInc", "Zoom Inc", MidiControlType::Button},
        {54, "ZoomDec", "Zoom Dec", MidiControlType::Button},
        {55, "QuickModeSave", "Quick Mode Save", MidiControlType::Button},
        {56, "QuickModeRestore", "Quick Mode Restore", MidiControlType::Button},
        {57, "CWXMacro1", "CW XMacro 1", MidiControlType::Button},
        {58, "CWXMacro2", "CWX Macro 2", MidiControlType::Button},
        {59, "CWXMacro3", "CWX Macro 3", MidiControlType::Button},
        {60, "CWXMacro4", "CWX Macro 4", MidiControlType::Button},
        {61, "CWXMacro5", "CWX Macro 5", MidiControlType::Button},
        {62, "CWXMacro6", "CWX Macro 6", MidiControlType::Button},
        {63, "CWXMacro7", "CWX Macro 7", MidiControlType::Button},
        {64, "CWXMacro8", "CWX Macro 8", MidiControlType::Button},
        {65, "CWXMacro9", "CWX Macro 9", MidiControlType::Button},
        {66, "CWXStop", "CWX Stop", MidiControlType::Button},
        {67, "MONOnOff", "MON On Off", MidiControlType::Button},
        {68, "PanCenter", "Pan Center", MidiControlType::Button},
        {69, "VACOnOff", "VAC On Off", MidiControlType::Button},
        {70, "IQtoVAC", "Rx1 IQ To VAC", MidiControlType::Button},
        {71, "IQtoVACRX2", "Rx2 IQ to VAC", MidiControlType::Button},
        {72, "VAC2OnOff", "VAC 2 On Off", MidiControlType::Button},
        {73, "CTunOnOff", "Click Tune On Off", MidiControlType::Button},
        {74, "ESCFormOnOff", "ESC Form On Off", MidiControlType::Button},
        {75, "MuteRX2OnOff", "RX2 Mute On Off", MidiControlType::Button},
        {76, "TunOnOff", "Tune On Off", MidiControlType::Button},
        {77, "TunerBypassOnOff", "Tuner Bypass", MidiControlType::Button},
        {78, "Band160m", "Band 160m", MidiControlType::Button},
        {79, "Band80m", "Band 80m", MidiControlType::Button},
        {80, "Band60m", "Band 60m", MidiControlType::Button},
        {81, "Band40m", "Band 40m", MidiControlType::Button},
        {82, "Band30m", "Band 30m", MidiControlType::Button},
        {83, "Band20m", "Band 20m", MidiControlType::Button},
        {84, "Band17m", "Band 17m", MidiControlType::Button},
        {85, "Band15m", "Band 15m", MidiControlType::Button},
        {86, "Band12m", "Band 12m", MidiControlType::Button},
        {87, "Band10m", "Band 10m", MidiControlType::Button},
        {88, "Band6m", "Band 6m", MidiControlType::Button},
        {89, "Band2m", "Band 2m", MidiControlType::Button},
        {90, "Band160mRX2", "RX2 Band 160m", MidiControlType::Button},
        {91, "Band80mRX2", "RX2 Band 80m", MidiControlType::Button},
        {92, "Band60mRX2", "RX2 Band 60m", MidiControlType::Button},
        {93, "Band40mRX2", "RX2 Band 40m", MidiControlType::Button},
        {94, "Band30mRX2", "RX2 Band 30m", MidiControlType::Button},
        {95, "Band20mRX2", "RX2 Band 20m", MidiControlType::Button},
        {96, "Band17mRX2", "RX2 Band 17m", MidiControlType::Button},
        {97, "Band15mRX2", "RX2 Band 15m", MidiControlType::Button},
        {98, "Band12mRX2", "RX2 Band 12m", MidiControlType::Button},
        {99, "Band10mRX2", "RX2 Band 10m", MidiControlType::Button},
        {500, "Band6mRX2", "RX2 Band 6m", MidiControlType::Button},
        {501, "Band2mRX2", "Band2mRX2", MidiControlType::Button},
        {502, "ModeSSB", "Mode SSB", MidiControlType::Button},
        {503, "ModeLSB", "Mode LSB", MidiControlType::Button},
        {504, "ModeUSB", "Mode USB", MidiControlType::Button},
        {505, "ModeDSB", "Mode DSB", MidiControlType::Button},
        {506, "ModeCW", "Mode CW", MidiControlType::Button},
        {507, "ModeCWL", "Mode CWL", MidiControlType::Button},
        {508, "ModeCWU", "Mode CWU", MidiControlType::Button},
        {509, "ModeFM", "Mode FM", MidiControlType::Button},
        {510, "ModeAM", "Mode AM", MidiControlType::Button},
        {511, "ModeDIGU", "Mode DIGU", MidiControlType::Button},
        {512, "ModeSPEC", "Mode SPEC", MidiControlType::Button},
        {513, "ModeDIGL", "Mode DIGL", MidiControlType::Button},
        {514, "ModeSAM", "Mode SAM", MidiControlType::Button},
        {515, "ModeDRM", "Mode DRM", MidiControlType::Button},
        {520, "MoveVFOADown100Khz", "Move VFOA Down 100Khz", MidiControlType::Button},
        {521, "MoveVFOAUp100Khz", "Move VFOA Up 100Khz", MidiControlType::Button},
        {101, "ChangeFreqVfoA", "Change Freq Vfo A", MidiControlType::RelativeWheel},
        {102, "ChangeFreqVfoB", "Change Freq Vfo B", MidiControlType::RelativeWheel},
        {103, "FilterBandwidth", "FilterBandwidth", MidiControlType::RelativeWheel},
        {104, "RIT_inc", "RIT", MidiControlType::RelativeWheel},
        {105, "XIT_inc", "XIT", MidiControlType::RelativeWheel},
        {106, "ZoomSliderInc", "Zoom", MidiControlType::RelativeWheel},
        {107, "FilterHigh", "Filter High", MidiControlType::RelativeWheel},
        {108, "FilterLow", "Filter Low", MidiControlType::RelativeWheel},
        {109, "PanSliderInc", "Pan", MidiControlType::RelativeWheel},
        {110, "MultiStepVfoA", "Multi Step Vfo A", MidiControlType::RelativeWheel},
        {201, "RIT", "RIT", MidiControlType::AbsoluteKnob},
        {111, "CWBreakIn", "Manual or Semi Break-In", MidiControlType::Button},
        {112, "CWQSK", "Semi or QSK Break-In", MidiControlType::Button},
        {202, "XIT", "XIT", MidiControlType::AbsoluteKnob},
        {203, "FilterShift", "Filter Shift", MidiControlType::AbsoluteKnob},
        {204, "VolumeVfoA", "Volume VfoA", MidiControlType::AbsoluteKnob},
        {205, "VolumeVfoB", "Volume VfoB", MidiControlType::AbsoluteKnob},
        {206, "RatioMainSubRx", "Ratio Main Sub Rx", MidiControlType::AbsoluteKnob},
        {207, "PreAmpSettingsKnob", "PreAmp Setting", MidiControlType::AbsoluteKnob},
        {208, "CWSpeed", "CW Speed", MidiControlType::AbsoluteKnob},
        {209, "SetAFGain", "AF Gain", MidiControlType::AbsoluteKnob},
        {210, "AGCLevel", "RX1 AGC Level", MidiControlType::AbsoluteKnob},
        {211, "DriveLevel", "DriveLevel", MidiControlType::AbsoluteKnob},
        {212, "MicGain", "MicGain", MidiControlType::AbsoluteKnob},
        {213, "DXLevel", "DXLevel", MidiControlType::AbsoluteKnob},
        {214, "CPDRLevel", "CPDRLevel", MidiControlType::AbsoluteKnob},
        {215, "VOXGain", "VOXGain", MidiControlType::AbsoluteKnob},
        {216, "DEXPThreshold", "DEXP Threshold", MidiControlType::AbsoluteKnob},
        {217, "SquelchControl", "Squelch", MidiControlType::AbsoluteKnob},
        {218, "RX2AGCLevel", "RX2 AGC Level", MidiControlType::AbsoluteKnob},
        {219, "TXAFMonitor", "TX AF Monitor", MidiControlType::AbsoluteKnob},
        {220, "AGCModeKnob", "AGC Mode", MidiControlType::AbsoluteKnob},
        {221, "ZoomSliderFix", "Zoom", MidiControlType::AbsoluteKnob},
        {222, "RX2Volume", "RX2 Volume", MidiControlType::AbsoluteKnob},
        {223, "PanSlider", "Pan", MidiControlType::AbsoluteKnob},
        {224, "VACGainRX", "VAC Gain RX", MidiControlType::AbsoluteKnob},
        {225, "VACGainTX", "VAC Gain TX", MidiControlType::AbsoluteKnob},
        {226, "VAC2GainRX", "VAC2 Gain RX", MidiControlType::AbsoluteKnob},
        {227, "VAC2GainTX", "VAC2 Gain TX", MidiControlType::AbsoluteKnob},
        {228, "WaterfallLowLimit", "Waterfall Low Limit", MidiControlType::AbsoluteKnob},
        {229, "WaterfallHighLimit", "Waterfall High Limit", MidiControlType::AbsoluteKnob},
        {230, "RX2Pan", "Stereo Balance RX2 (PAN)", MidiControlType::AbsoluteKnob},
        {241, "VolumeVfoA_inc", "Volume VfoA Incr", MidiControlType::RelativeWheel},
        {242, "VolumeVfoB_inc", "Volume VfoB Incr", MidiControlType::RelativeWheel},
        {243, "AGCLevel_inc", "RX1 AGC Level Incr", MidiControlType::RelativeWheel},
        {244, "RX2AGCLevel_inc", "RX2 AGC Level Incr", MidiControlType::RelativeWheel},
        {245, "CWSpeed_inc", "CW Speed Incr", MidiControlType::RelativeWheel},
        {246, "APF_OnOff", "Audio Peak Filter On Off", MidiControlType::Button},
        {247, "APFFreq", "Audio Peak Filter Tune", MidiControlType::AbsoluteKnob},
        {248, "APFBandwidth", "Audio Peak Filter Bandwidth", MidiControlType::AbsoluteKnob},
        {249, "APFGain", "Audio Peak Filter Gain", MidiControlType::AbsoluteKnob},
        {250, "Rx2NoiseReductionOnOff", "Rx2 Noise Reduction1 On Off", MidiControlType::Button},
        {251, "Rx2NoiseReduction2OnOff", "Rx2 Noise Reduction2 On Off", MidiControlType::Button},
        {309, "Rx2NoiseReduction3OnOff", "Rx2 Noise Reduction 3 On Off", MidiControlType::Button},
        {310, "Rx2NoiseReduction4OnOff", "Rx2 Noise Reduction 4 On Off", MidiControlType::Button},
        {311, "Rx2NoiseReduction4Amount", "Rx2 Noise Reduction 4 Amount", MidiControlType::AbsoluteKnob},
        {252, "MidiMessagesPerTuneStepUp", "Increase wheel rotation per VFO tune step", MidiControlType::Button},
        {253, "MidiMessagesPerTuneStepDown", "Decrease wheel rotation per VFO tune step", MidiControlType::Button},
        {254, "MidiMessagesPerTuneStepToggle", "VFO Wheel Sensitivity High/Low Toggle", MidiControlType::Button},
        {255, "DriveLevel_inc", "Drive Level Increment", MidiControlType::RelativeWheel},
        {256, "LockVFOAOnOff", "Lock VFO A", MidiControlType::Button},
        {257, "LockVFOBOnOff", "Lock VFO B", MidiControlType::Button},
        {258, "DiversityFormOpen", "Diversity Form Open", MidiControlType::Button},
        {259, "DiversityEnable", "Diversity Enable", MidiControlType::Button},
        {260, "DiversityPhase", "Diversity Phase", MidiControlType::RelativeWheel},
        {261, "DiversityGain", "Diversity Gain", MidiControlType::RelativeWheel},
        {262, "DiversityReference", "Diversity RX Reference", MidiControlType::Button},
        {263, "DiversitySource", "Diversity RX Source", MidiControlType::Button},
        {264, "TwoToneOnOff", "2Tone On Off", MidiControlType::Button},
        {265, "PSOnOff", "PS-A On Off", MidiControlType::Button},
        {266, "MoveVFOBDown100Khz", "Move VFOB Down 100Khz", MidiControlType::Button},
        {267, "MoveVFOBUp100Khz", "Move VFOB Up 100Khz", MidiControlType::Button},
        {268, "RX2AutoNotchOnOff", "RX2 Auto Notch On Off", MidiControlType::Button},
        {269, "Rx2ModeNext", "RX2 Mode Next", MidiControlType::Button},
        {270, "Rx2ModePrev", "RX2 Mode Prev", MidiControlType::Button},
        {271, "Rx2FilterWider", "RX2 Filter Wider", MidiControlType::Button},
        {272, "Rx2FilterNarrower", "RX2 Filter Narrower", MidiControlType::Button},
        {273, "RX2AGCModeUp", "RX2 AGC Mode Up", MidiControlType::Button},
        {274, "RX2AGCModeDown", "RX2 AGC Mode Down", MidiControlType::Button},
        {275, "RX2CTunOnOff", "RX2 CTUN On Off", MidiControlType::Button},
        {276, "RX2ModeSSB", "RX2 Mode SSB", MidiControlType::Button},
        {277, "RX2ModeLSB", "RX2 Mode LSB", MidiControlType::Button},
        {278, "RX2ModeUSB", "RX2 Mode USB", MidiControlType::Button},
        {279, "RX2ModeDSB", "RX2 Mode DSB", MidiControlType::Button},
        {280, "RX2ModeCW", "RX2 Mode CW", MidiControlType::Button},
        {281, "RX2ModeCWL", "RX2 Mode CWL", MidiControlType::Button},
        {282, "RX2ModeCWU", "RX2 Mode CWU", MidiControlType::Button},
        {283, "RX2ModeFM", "RX2 Mode FM", MidiControlType::Button},
        {284, "RX2ModeAM", "RX2 Mode AM", MidiControlType::Button},
        {285, "RX2ModeDIGU", "RX2 Mode DIGU", MidiControlType::Button},
        {286, "RX2ModeSPEC", "RX2 Mode SPEC", MidiControlType::Button},
        {287, "RX2ModeDIGL", "RX2 Mode DIGL", MidiControlType::Button},
        {288, "RX2ModeSAM", "RX2 Mode SAM", MidiControlType::Button},
        {289, "RX2ModeDRM", "RX2 Mode DRM", MidiControlType::Button},
        {290, "CloseConsole", "Close Thetis", MidiControlType::Button},
        {291, "ToggleTX", "Toggle TX VFOA VFOB", MidiControlType::Button},
        {292, "RX2AGCModeKnob", "RX2 AGC Mode", MidiControlType::AbsoluteKnob},
        {293, "TUNPowerLevel", "TUN Power Level", MidiControlType::AbsoluteKnob},
        {294, "RX2SquelchOnOff", "RX2 Squelch On Off", MidiControlType::Button},
        {295, "RX2SquelchControl", "RX2 Squelch Level", MidiControlType::AbsoluteKnob},
        {296, "TXFilterHigh", "TX Filter high", MidiControlType::RelativeWheel},
        {297, "TXFilterLow", "TX Filter low", MidiControlType::RelativeWheel},
        {298, "ExternalPAOnOff", "External PA On Off", MidiControlType::Button},
        {299, "ZoomToBandRecall", "Zoom To Band Recall", MidiControlType::Button},
        {300, "ZoomToBandStore", "Zoom To Band Store", MidiControlType::Button},
        {301, "RX1AutoAGC", "RX1 Auto AGC compensation", MidiControlType::Button},
        {302, "RX2AutoAGC", "RX2 Auto AGC compensation", MidiControlType::Button},
        {303, "SwapVFOWheels", "Swap VFO Wheels", MidiControlType::Button},
        {304, "QuickSplitOnOff", "Quick Split On Off", MidiControlType::Button},
        {305, "QuickSplitOnOffandSplitOnOff", "Quick Split + VFO Split On Off", MidiControlType::Button},
        {306, "QuickPlayOnOff", "Quick Play Wave File", MidiControlType::Button},
        {307, "QuickRecOnOff", "Quick Rec Wave File", MidiControlType::Button},
        {308, "AudioAmpOnOff", "Audio Amp On Off", MidiControlType::Button},
        {312, "APFType_doublepole", "APF Type Double Pole", MidiControlType::Button},
        {313, "APFType_matched", "APF Type Matched", MidiControlType::Button},
        {314, "APFType_gaussian", "APF Type Gaussian", MidiControlType::Button},
        {315, "APFType_biquad", "APF Type Bi-Quad", MidiControlType::Button},
        {700, "ToggleVFOWheel", "Toggle Wheel to VFOA/VFOB", MidiControlType::Button},
        {800, "CWXKey", "CWX Key", MidiControlType::Button},
        {801, "CWXPTT", "CWX PTT", MidiControlType::Button},
    };
    return commands;
}

const std::vector<ThetisLink>& ThetisLinks() {
    static const std::vector<ThetisLink> links = {
        {1, MidiCommandId::CopyVfoAtoB, 0, nullptr}, // VfoAtoB
        {2, MidiCommandId::CopyVfoBtoA, 0, nullptr}, // VfoBtoA
        {3, MidiCommandId::VfoSwap, 0, nullptr}, // VfoSwap
        {4, MidiCommandId::SplitToggle, 0, nullptr}, // SplitOnOff
        {6, MidiCommandId::RitToggle, 0, nullptr}, // RitOnOff
        {8, MidiCommandId::RitClear, 0, nullptr}, // RIT_clear
        {11, MidiCommandId::VfoSyncToggle, 0, nullptr}, // VfoSyncOnOff
        {13, MidiCommandId::PttToggle, 0, nullptr}, // MOXOnOff
        {14, MidiCommandId::VoxToggle, 0, nullptr}, // VOXOnOff
        {76, MidiCommandId::TuneToggle, 0, nullptr}, // TunOnOff
        {264, MidiCommandId::TwoToneToggle, 0, nullptr}, // TwoToneOnOff
        {16, MidiCommandId::Nb1Toggle, 0, nullptr}, // Rx1NoiseBlanker1OnOff
        {17, MidiCommandId::Nb2Toggle, 0, nullptr}, // Rx1Noiseblanker2OnOff
        {18, MidiCommandId::AnfToggle, 0, nullptr}, // AutoNotchOnOff
        {19, MidiCommandId::NoiseReductionToggle, 0, nullptr}, // NoiseReductionOnOff
        {20, MidiCommandId::SpectralNrToggle, 0, nullptr}, // NoiseReduction2OnOff
        {113, MidiCommandId::NeuralNrToggle, 0, nullptr}, // NoiseReduction3OnOff
        {21, MidiCommandId::BinauralToggle, 0, nullptr}, // BinauralOnOff
        {22, MidiCommandId::FilterWidthStepWide, 0, nullptr}, // Rx1FilterWider
        {23, MidiCommandId::FilterWidthStepNarrow, 0, nullptr}, // Rx1FilterNarrower
        {24, MidiCommandId::ModeStepUp, 0, nullptr}, // Rx1ModeNext
        {25, MidiCommandId::ModeStepDown, 0, nullptr}, // Rx1ModePrev
        {26, MidiCommandId::TuneStepUp, 0, nullptr}, // TuningStepUp
        {27, MidiCommandId::TuneStepDown, 0, nullptr}, // TuningStepDown
        {28, MidiCommandId::BandStepUp, 0, nullptr}, // BandUp
        {29, MidiCommandId::BandStepDown, 0, nullptr}, // BandDown
        {30, MidiCommandId::RadioConnectToggle, 0, nullptr}, // StartOnOff
        {32, MidiCommandId::CompressorToggle, 0, nullptr}, // CompanderOnOff
        {34, MidiCommandId::DexpToggle, 0, nullptr}, // DEXPOnOff
        {35, MidiCommandId::Rx2Enable, 0, nullptr}, // RX2OnOff
        {39, MidiCommandId::Rx2BandStepUp, 0, nullptr}, // Rx2BandUp
        {40, MidiCommandId::Rx2BandStepDown, 0, nullptr}, // Rx2BandDown
        {41, MidiCommandId::RxEqToggle, 0, nullptr}, // RXEQOnOff
        {42, MidiCommandId::TxEqToggle, 0, nullptr}, // TXEQOnOff
        {43, MidiCommandId::SquelchToggle, 0, nullptr}, // SquelchOnOff
        {44, MidiCommandId::SnbToggle, 0, nullptr}, // SpectralNoiseBlankerOnOff
        {47, MidiCommandId::Rx2SnbToggle, 0, nullptr}, // SpectralNoiseBlankerRx2OnOff
        {45, MidiCommandId::AgcModeUp, 0, nullptr}, // AGCModeUp
        {46, MidiCommandId::AgcModeDown, 0, nullptr}, // AGCModeDown
        {53, MidiCommandId::ZoomIn, 0, nullptr}, // ZoomInc
        {54, MidiCommandId::ZoomOut, 0, nullptr}, // ZoomDec
        {67, MidiCommandId::TxMonitorToggle, 0, nullptr}, // MONOnOff
        {68, MidiCommandId::PanCentre, 0, nullptr}, // PanCenter
        {69, MidiCommandId::VacToggle, 0, nullptr}, // VACOnOff
        {72, MidiCommandId::Vac2Toggle, 0, nullptr}, // VAC2OnOff
        {78, MidiCommandId::BandSelectDirect, 0, "160m"}, // Band160m
        {90, MidiCommandId::Rx2BandSelectDirect, 0, "160m"}, // Band160mRX2
        {79, MidiCommandId::BandSelectDirect, 0, "80m"}, // Band80m
        {91, MidiCommandId::Rx2BandSelectDirect, 0, "80m"}, // Band80mRX2
        {80, MidiCommandId::BandSelectDirect, 0, "60m"}, // Band60m
        {92, MidiCommandId::Rx2BandSelectDirect, 0, "60m"}, // Band60mRX2
        {81, MidiCommandId::BandSelectDirect, 0, "40m"}, // Band40m
        {93, MidiCommandId::Rx2BandSelectDirect, 0, "40m"}, // Band40mRX2
        {82, MidiCommandId::BandSelectDirect, 0, "30m"}, // Band30m
        {94, MidiCommandId::Rx2BandSelectDirect, 0, "30m"}, // Band30mRX2
        {83, MidiCommandId::BandSelectDirect, 0, "20m"}, // Band20m
        {95, MidiCommandId::Rx2BandSelectDirect, 0, "20m"}, // Band20mRX2
        {84, MidiCommandId::BandSelectDirect, 0, "17m"}, // Band17m
        {96, MidiCommandId::Rx2BandSelectDirect, 0, "17m"}, // Band17mRX2
        {85, MidiCommandId::BandSelectDirect, 0, "15m"}, // Band15m
        {97, MidiCommandId::Rx2BandSelectDirect, 0, "15m"}, // Band15mRX2
        {86, MidiCommandId::BandSelectDirect, 0, "12m"}, // Band12m
        {98, MidiCommandId::Rx2BandSelectDirect, 0, "12m"}, // Band12mRX2
        {87, MidiCommandId::BandSelectDirect, 0, "10m"}, // Band10m
        {99, MidiCommandId::Rx2BandSelectDirect, 0, "10m"}, // Band10mRX2
        {88, MidiCommandId::BandSelectDirect, 0, "6m"}, // Band6m
        {500, MidiCommandId::Rx2BandSelectDirect, 0, "6m"}, // Band6mRX2
        {503, MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Lsb), nullptr}, // ModeLSB
        {277, MidiCommandId::Rx2ModeSelectDirect, static_cast<int>(RxMode::Lsb), nullptr}, // RX2ModeLSB
        {504, MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Usb), nullptr}, // ModeUSB
        {278, MidiCommandId::Rx2ModeSelectDirect, static_cast<int>(RxMode::Usb), nullptr}, // RX2ModeUSB
        {505, MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Dsb), nullptr}, // ModeDSB
        {279, MidiCommandId::Rx2ModeSelectDirect, static_cast<int>(RxMode::Dsb), nullptr}, // RX2ModeDSB
        {507, MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::CwL), nullptr}, // ModeCWL
        {281, MidiCommandId::Rx2ModeSelectDirect, static_cast<int>(RxMode::CwL), nullptr}, // RX2ModeCWL
        {508, MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::CwU), nullptr}, // ModeCWU
        {282, MidiCommandId::Rx2ModeSelectDirect, static_cast<int>(RxMode::CwU), nullptr}, // RX2ModeCWU
        {509, MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Fm), nullptr}, // ModeFM
        {283, MidiCommandId::Rx2ModeSelectDirect, static_cast<int>(RxMode::Fm), nullptr}, // RX2ModeFM
        {510, MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Am), nullptr}, // ModeAM
        {284, MidiCommandId::Rx2ModeSelectDirect, static_cast<int>(RxMode::Am), nullptr}, // RX2ModeAM
        {511, MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::DigU), nullptr}, // ModeDIGU
        {285, MidiCommandId::Rx2ModeSelectDirect, static_cast<int>(RxMode::DigU), nullptr}, // RX2ModeDIGU
        {512, MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Spec), nullptr}, // ModeSPEC
        {286, MidiCommandId::Rx2ModeSelectDirect, static_cast<int>(RxMode::Spec), nullptr}, // RX2ModeSPEC
        {513, MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::DigL), nullptr}, // ModeDIGL
        {287, MidiCommandId::Rx2ModeSelectDirect, static_cast<int>(RxMode::DigL), nullptr}, // RX2ModeDIGL
        {514, MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Sam), nullptr}, // ModeSAM
        {288, MidiCommandId::Rx2ModeSelectDirect, static_cast<int>(RxMode::Sam), nullptr}, // RX2ModeSAM
        {515, MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Drm), nullptr}, // ModeDRM
        {289, MidiCommandId::Rx2ModeSelectDirect, static_cast<int>(RxMode::Drm), nullptr}, // RX2ModeDRM
        {521, MidiCommandId::VfoAUp100k, 0, nullptr}, // MoveVFOAUp100Khz
        {520, MidiCommandId::VfoADown100k, 0, nullptr}, // MoveVFOADown100Khz
        {267, MidiCommandId::VfoBUp100k, 0, nullptr}, // MoveVFOBUp100Khz
        {266, MidiCommandId::VfoBDown100k, 0, nullptr}, // MoveVFOBDown100Khz
        {101, MidiCommandId::VfoTuneStep, 0, nullptr}, // ChangeFreqVfoA
        {102, MidiCommandId::Vfo2TuneStep, 0, nullptr}, // ChangeFreqVfoB
        {103, MidiCommandId::RxFilterWidthWheelAdjust, 0, nullptr}, // FilterBandwidth
        {104, MidiCommandId::RitOffsetWheelAdjust, 0, nullptr}, // RIT_inc
        {106, MidiCommandId::ZoomWheel, 0, nullptr}, // ZoomSliderInc
        {109, MidiCommandId::PanWheel, 0, nullptr}, // PanSliderInc
        {201, MidiCommandId::RitOffsetAdjust, 0, nullptr}, // RIT
        {203, MidiCommandId::IfShiftKnob, 0, nullptr}, // FilterShift
        {204, MidiCommandId::Rx1VolumeAdjust, 0, nullptr}, // VolumeVfoA
        {209, MidiCommandId::Rx1VolumeAdjust, 0, nullptr}, // SetAFGain
        {205, MidiCommandId::Rx2VolumeAdjust, 0, nullptr}, // VolumeVfoB
        {222, MidiCommandId::Rx2VolumeAdjust, 0, nullptr}, // RX2Volume
        {208, MidiCommandId::CwSpeedKnob, 0, nullptr}, // CWSpeed
        {210, MidiCommandId::AgcThresholdKnob, 0, nullptr}, // AGCLevel
        {211, MidiCommandId::TxPowerAdjust, 0, nullptr}, // DriveLevel
        {212, MidiCommandId::MicGainAdjust, 0, nullptr}, // MicGain
        {214, MidiCommandId::CompressorGainAdjust, 0, nullptr}, // CPDRLevel
        {215, MidiCommandId::VoxThresholdAdjust, 0, nullptr}, // VOXGain
        {216, MidiCommandId::DexpThresholdKnob, 0, nullptr}, // DEXPThreshold
        {217, MidiCommandId::SquelchThresholdAdjust, 0, nullptr}, // SquelchControl
        {218, MidiCommandId::Rx2AgcThresholdKnob, 0, nullptr}, // RX2AGCLevel
        {219, MidiCommandId::TxMonitorLevelKnob, 0, nullptr}, // TXAFMonitor
        {220, MidiCommandId::AgcModeSelect, 0, nullptr}, // AGCModeKnob
        {221, MidiCommandId::Rx1SpectrumZoomAdjust, 0, nullptr}, // ZoomSliderFix
        {223, MidiCommandId::PanKnob, 0, nullptr}, // PanSlider
        {224, MidiCommandId::VacRxGainKnob, 0, nullptr}, // VACGainRX
        {225, MidiCommandId::VacTxGainKnob, 0, nullptr}, // VACGainTX
        {226, MidiCommandId::Vac2RxGainKnob, 0, nullptr}, // VAC2GainRX
        {227, MidiCommandId::Vac2TxGainKnob, 0, nullptr}, // VAC2GainTX
        {230, MidiCommandId::Rx2BalanceKnob, 0, nullptr}, // RX2Pan
        {241, MidiCommandId::Rx1VolumeWheel, 0, nullptr}, // VolumeVfoA_inc
        {242, MidiCommandId::Rx2VolumeWheel, 0, nullptr}, // VolumeVfoB_inc
        {243, MidiCommandId::AgcThresholdWheel, 0, nullptr}, // AGCLevel_inc
        {244, MidiCommandId::Rx2AgcThresholdWheel, 0, nullptr}, // RX2AGCLevel_inc
        {245, MidiCommandId::CwSpeedWheel, 0, nullptr}, // CWSpeed_inc
        {255, MidiCommandId::TxPowerWheel, 0, nullptr}, // DriveLevel_inc
        {250, MidiCommandId::Rx2NoiseReductionToggle, 0, nullptr}, // Rx2NoiseReductionOnOff
        {251, MidiCommandId::Rx2SpectralNrToggle, 0, nullptr}, // Rx2NoiseReduction2OnOff
        {252, MidiCommandId::WheelStepsUp, 0, nullptr}, // MidiMessagesPerTuneStepUp
        {253, MidiCommandId::WheelStepsDown, 0, nullptr}, // MidiMessagesPerTuneStepDown
        {254, MidiCommandId::WheelStepsToggle, 0, nullptr}, // MidiMessagesPerTuneStepToggle
        {303, MidiCommandId::WheelSwapVfo, 0, nullptr}, // SwapVFOWheels
        {700, MidiCommandId::WheelSwapVfo, 0, nullptr}, // ToggleVFOWheel
        {265, MidiCommandId::PureSignalToggle, 0, nullptr}, // PSOnOff
        {268, MidiCommandId::Rx2AnfToggle, 0, nullptr}, // RX2AutoNotchOnOff
        {269, MidiCommandId::Rx2ModeStepUp, 0, nullptr}, // Rx2ModeNext
        {270, MidiCommandId::Rx2ModeStepDown, 0, nullptr}, // Rx2ModePrev
        {271, MidiCommandId::Rx2FilterWider, 0, nullptr}, // Rx2FilterWider
        {272, MidiCommandId::Rx2FilterNarrower, 0, nullptr}, // Rx2FilterNarrower
        {273, MidiCommandId::Rx2AgcModeUp, 0, nullptr}, // RX2AGCModeUp
        {274, MidiCommandId::Rx2AgcModeDown, 0, nullptr}, // RX2AGCModeDown
        {292, MidiCommandId::Rx2AgcModeKnob, 0, nullptr}, // RX2AGCModeKnob
        {293, MidiCommandId::TunePowerKnob, 0, nullptr}, // TUNPowerLevel
        {294, MidiCommandId::Rx2SquelchToggle, 0, nullptr}, // RX2SquelchOnOff
        {295, MidiCommandId::Rx2SquelchKnob, 0, nullptr}, // RX2SquelchControl
        {301, MidiCommandId::AutoAgcToggle, 0, nullptr}, // RX1AutoAGC
        {302, MidiCommandId::Rx2AutoAgcToggle, 0, nullptr}, // RX2AutoAGC
        {304, MidiCommandId::QuickSplit, 0, nullptr}, // QuickSplitOnOff
        // Added 2026-12-02. Thetis's quick wave file is the nearest thing here to these: T1's receive recording and Instant Replay.
        {15, MidiCommandId::RxMuteToggle, 0, nullptr}, // MuteOnOff
        {306, MidiCommandId::ReplayRecent, 0, nullptr}, // QuickPlayOnOff
        {307, MidiCommandId::RecordToggle, 0, nullptr}, // QuickRecOnOff
    };
    return links;
}

const ThetisCommand* FindThetisCommand(int thetisId) {
    for (const ThetisCommand& command : ThetisCommands()) {
        if (command.id == thetisId) return &command;
    }
    return nullptr;
}

const ThetisLink* FindThetisLink(int thetisId) {
    for (const ThetisLink& link : ThetisLinks()) {
        if (link.thetisId == thetisId) return &link;
    }
    return nullptr;
}

} // namespace hl2::midi
