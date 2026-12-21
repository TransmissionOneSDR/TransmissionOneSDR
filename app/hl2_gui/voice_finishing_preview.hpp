#pragma once

#include <array>
#include <vector>

// Voice finishing preview (2026-11-22, user: after the TX Mic Wizard's auto setup, "a before and after playback that lets me hear how the different settings sound"): renders a recording
// through the SAME de-esser and plate reverb the transmit chain uses (hl2::audio::TxFinishingChain), offline, with any set of finishing options, so the wizard can play it without and with
// them. Plain functions with no Qt in them, so they can be tested on their own.
namespace hl2::gui {

struct VoiceFinishingSettings {
    bool deEsser = false;
    double deEsserFreqHz = 6500.0;
    double deEsserThresholdDb = -24.0;
    double deEsserRatio = 4.0;
    bool reverb = false;
    double reverbDamping = 0.5;
    double reverbDecay = 0.5;
    double reverbMix = 0.15;
    double reverbPredelayMs = 10.0;
    // 2026-11-22: the pop filter (tx_voice_stages.hpp)
    bool popFilter = false;
    double popThresholdDb = -24.0;
    double popDepth = 0.8;
    bool exciter = false;
    double exciterFreqHz = 1500.0;
    double exciterDrive = 6.0;
    double exciterMix = 0.25;   // 0 - 1
};

/// A named reverb to try (the four numbers the Settings > Transmit voice finishing page has).
struct ReverbPreset {
    const char* name;
    double damping;
    double decay;
    double mix;
    double predelayMs;
};

/// The presets the wizard offers besides "my current settings": from a barely-there room to a large hall.
inline constexpr std::array<ReverbPreset, 4> kReverbPresets = {{
    {"Small room (light)", 0.60, 0.30, 0.10, 6.0},
    {"Studio", 0.50, 0.50, 0.15, 12.0},
    {"Warm hall", 0.65, 0.70, 0.20, 25.0},
    {"Large hall", 0.40, 0.85, 0.25, 40.0},
}};

/// `input` (mono, at `sampleRate`) with the chosen finishing applied, the same way the transmitter does it. With the reverb on, a short silent tail is added so the reverb can ring out.
/// With nothing switched on the result is the input, unchanged.
[[nodiscard]] std::vector<float> RenderWithFinishing(const std::vector<float>& input, int sampleRate, const VoiceFinishingSettings& settings);

/// How the other station hears you: `input` with band noise added (`noiseBelowVoiceDb` dB below the voice) and then only the transmit passband (`lowHz` to `highHz`) kept, as a narrow SSB
/// receiver would play it. The noise is the same every time, so two playbacks differ only by what was done to the voice.
[[nodiscard]] std::vector<float> AsHeardOnTheAir(const std::vector<float>& input, int sampleRate, double lowHz, double highHz, double noiseBelowVoiceDb = 28.0);

}  // namespace hl2::gui
