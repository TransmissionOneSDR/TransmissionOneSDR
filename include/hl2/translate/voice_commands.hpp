#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace hl2::translate {

/// What a spoken command asks the program to do. Voice control is for operating the RECEIVER hands-free (and eyes-free); no command
/// ever transmits - a request that sounds like transmitting is refused (`RefusedTransmit`) and the operator is told to use the
/// normal PTT.
enum class VoiceAction {
    None,               ///< not understood
    RefusedTransmit,    ///< asked to transmit / key / tune the transmitter
    TuneFrequency,      ///< number = megahertz
    SelectBand,         ///< number = metres (40 -> the 40 m band)
    StepBand,           ///< number = +1 / -1
    SetMode,            ///< text = "USB" "LSB" "CW" "AM" "FM" "SAM" "DIG"
    StepFrequency,      ///< number = signed hertz to move
    VolumeSet,          ///< number = percent 0..100
    VolumeChange,       ///< number = signed percent points
    Mute,               ///< flag = true to mute, false to unmute
    NoiseReduction,     ///< flag = on/off
    NoiseBlanker,       ///< flag = on/off
    AutoNotch,          ///< flag = on/off
    FilterWider,
    FilterNarrower,
    ReadFrequency,      ///< "what is the frequency"
    ReadSignal,         ///< "what is the signal"
    ReadStatus,         ///< frequency, mode, band and signal together
    ReplayLast,         ///< number = seconds
    StopReplay,
    ReadBandConditions,
    ReadCaptions,       ///< what was said last (the latest captions)
    ReadStations,       ///< the callsigns heard recently
    CaptionsOnOff,      ///< flag
    SpokenTranslationOnOff, ///< flag
    Help,
    Repeat,             ///< say the last answer again
    StopSpeaking,
};

struct VoiceCommand {
    VoiceAction action = VoiceAction::None;
    double number = 0.0;
    bool flag = false;
    std::string text;
    /// What was understood, as a short spoken confirmation prefix ("Forty metres"); filled by the parser where it helps.
    std::string echo;
};

/// Understands one spoken command as written by the speech recogniser ("Tune to seven point one nine five.", "40 meters", "volume
/// up", "noise reduction on"). Case, punctuation, filler words ("please", "the") and number words ("forty", "seven point one nine
/// five") are handled. Anything else gives VoiceAction::None.
[[nodiscard]] VoiceCommand ParseVoiceCommand(std::string_view heard);

/// Reads a number written in words or digits ("seven point one nine five" -> 7.195, "forty" -> 40, "one hundred and sixty" -> 160,
/// "14.2" -> 14.2). Returns false if the words are not a number. Spoken digits are read one at a time after "point".
[[nodiscard]] bool ParseSpokenNumber(const std::vector<std::string>& words, double& value);

/// The text that lists what can be said, for the "What can I say?" help (also spoken).
[[nodiscard]] std::string VoiceCommandHelpText();

} // namespace hl2::translate
