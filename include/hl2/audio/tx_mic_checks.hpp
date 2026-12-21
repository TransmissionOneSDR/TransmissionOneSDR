#pragma once

#include <span>
#include <string>
#include <vector>

// How the microphone is set up, judged from the TX Mic Wizard's recordings (2026-12-17): room echo, popping on "p" and "b",
// and how close the speaker is. No setting in the app can put these right, so the wizard only says what to move.
namespace hl2::audio {

struct MicSetupChecks {
    double echoSeconds = 0.0;    // roughly how long the room takes to die away by 60 dB; 0 = could not be judged
    int pops = 0;                // thumps of very low sound in the recording
    double speechSeconds = 0.0;  // how much of the recording was speech
    double bassTiltDb = 0.0;     // 80-250 Hz against 500-2000 Hz while speaking
    bool lively = false;         // the room rings
    bool popping = false;
    bool tooClose = false;       // boomy: the bass lift of a microphone right at the mouth
    bool tooFar = false;         // the room is heard along with a weak voice
};

/// `speech` is the raw recording of talking; `noise` the room with nobody speaking (may be empty).
[[nodiscard]] MicSetupChecks CheckMicSetup(std::span<const float> speech, std::span<const float> noise, double sampleRateHz);

/// What to tell the operator, one line per finding; a single all-clear line when there is nothing to change. Empty when there
/// was too little speech to judge.
[[nodiscard]] std::vector<std::string> MicSetupAdvice(const MicSetupChecks& checks);

} // namespace hl2::audio
