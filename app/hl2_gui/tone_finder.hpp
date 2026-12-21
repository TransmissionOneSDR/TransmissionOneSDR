#pragma once

// Finds the strongest steady tone in a stretch of receiver audio, for Zero beat (2026-11-29). WDSP's own peak detector
// gives only the level of the strongest bin, not where it is, so this is the program's own.

#include <optional>
#include <span>

namespace hl2::gui {

struct FoundTone {
    double hz = 0.0;
    double aboveNoiseDb = 0.0;   // over the typical level of the range searched
};

/// The strongest tone between lowHz and highHz, to about a hertz. Empty when nothing stands at least `neededDb` over the
/// rest of the range (noise only, or silence), when the range is empty, or with less than a tenth of a second of audio.
/// A keyed (Morse) tone is found as long as it is on for a fair part of the stretch.
[[nodiscard]] std::optional<FoundTone> FindStrongestTone(std::span<const float> audio, double sampleRate, double lowHz, double highHz,
                                                         double neededDb = 15.0);

/// The dial frequency that moves a tone heard at toneHz to pitchHz. upperSideband: the pitch rises as the dial goes down
/// (USB, CW-U); otherwise it rises as the dial goes up (LSB, CW-L).
[[nodiscard]] double ZeroBeatDialHz(double dialHz, double toneHz, double pitchHz, bool upperSideband);

} // namespace hl2::gui
