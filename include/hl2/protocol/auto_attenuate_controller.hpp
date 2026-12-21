#pragma once

#include <chrono>
#include <optional>

// Automatic RX attenuation (overload protection for the Hermes Lite 2 receiver). This project's own design, written
// from a behaviour description rather than derived from another application's code (rewritten 2026-09-25).
//
// The radio reports, with every received packet, whether its ADC clipped. A single clipped packet is normal noise
// and must not cause action, so the controller keeps a small "overload pressure" counter that rises by one for each
// overloaded observation and falls by one for each clean one (never below 0, never above OverloadLevelMax). Only
// when the pressure is strictly above OverloadSustainedThreshold - i.e. on the 4th consecutive overloaded
// observation - is the overload treated as real, and the controller then asks for AttenuationStepUpDb (3 dB) more
// attenuation.
//
// Two limits apply to that request. Auto-attenuation only steps when a whole step still fits under
// MaxAutoAttenuationDb (30), so it can reach 30 but never the absolute maximum of 31; that last dB is left for the
// operator. And every overloaded observation restarts the recovery hold timer, even when the ceiling blocked the
// step, so recovery never begins while the overload is still going on.
//
// Recovery is optional (UndoEnabled). When there has been no overload for longer than HoldDelaySeconds since the
// last activity, attenuation is eased back by AttenuationStepDownDb (1 dB) at a time, restarting the timer after
// each step, down to MinAttenuationDb (-28). The scale is the app's attenuation scale, where negative numbers mean
// MORE receiver gain than the attenuator's zero point (the HL2's gain register is a 6-bit direct-gain field; the app
// converts with `kRxGainBaseline - value` before sending it to the radio).
//
// The HL2 has a single ADC feeding every receiver, so there is one attenuation value and no per-band history.
namespace hl2::protocol {

class AutoAttenuateController {
public:
    static constexpr int OverloadLevelMax = 5;
    static constexpr int OverloadSustainedThreshold = 3;
    static constexpr int AttenuationStepUpDb = 3;
    static constexpr int AttenuationStepDownDb = 1;
    static constexpr int MaxAttenuationDb = 31;
    static constexpr int MinAttenuationDb = -28;
    /// Highest value auto-attenuation itself will step to: a whole step must fit below the absolute maximum, with
    /// one dB left over for manual adjustment.
    static constexpr int MaxAutoAttenuationDb = MaxAttenuationDb - 1;

    bool UndoEnabled = false;
    double HoldDelaySeconds = 5.0;

    /// Feeds one ADC-overload observation into the controller. Returns the attenuation to apply, or nullopt when
    /// nothing should change on this observation. `currentAttenuationDb` is the app's attenuation value
    /// (MinAttenuationDb..MaxAttenuationDb), NOT the raw radio register.
    [[nodiscard]] std::optional<int> Tick(bool overloaded, int currentAttenuationDb, std::chrono::steady_clock::time_point now);

    /// Forgets all accumulated pressure and timing - call on each fresh connect so a new session starts clean.
    void Reset();

private:
    using Clock = std::chrono::steady_clock;

    [[nodiscard]] bool CanStepUp(int currentAttenuationDb) const {
        return currentAttenuationDb + AttenuationStepUpDb <= MaxAutoAttenuationDb;
    }
    [[nodiscard]] bool HoldElapsed(Clock::time_point now) const {
        return std::chrono::duration<double>(now - *_lastActivity).count() > HoldDelaySeconds;
    }

    int _pressure = 0;                          // leaky overload counter, 0..OverloadLevelMax
    std::optional<Clock::time_point> _lastActivity; // last sustained overload or recovery step; the hold timer's origin
};

} // namespace hl2::protocol
