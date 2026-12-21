#include "hl2/protocol/auto_attenuate_controller.hpp"

#include <algorithm>

namespace hl2::protocol {

std::optional<int> AutoAttenuateController::Tick(bool overloaded, int currentAttenuationDb, Clock::time_point now) {
    // The very first observation only starts the hold timer. Without a starting point a fresh controller would treat
    // the elapsed time as unlimited and could begin recovery before it had seen anything.
    if (!_lastActivity) _lastActivity = now;

    _pressure = std::clamp(_pressure + (overloaded ? 1 : -1), 0, OverloadLevelMax);

    if (_pressure > OverloadSustainedThreshold) {
        // Real overload: hold recovery off for as long as it lasts (even if the ceiling stops us adding more), then
        // ask for one more step if a whole step still fits under the auto ceiling.
        _lastActivity = now;
        if (CanStepUp(currentAttenuationDb)) return currentAttenuationDb + AttenuationStepUpDb;
        return std::nullopt;
    }

    // No sustained overload. Ease attenuation back only if the operator enabled recovery, there is room to go
    // down, and the receiver has been quiet for longer than the hold delay.
    if (UndoEnabled && currentAttenuationDb > MinAttenuationDb && HoldElapsed(now)) {
        _lastActivity = now;
        return currentAttenuationDb - AttenuationStepDownDb;
    }
    return std::nullopt;
}

void AutoAttenuateController::Reset() {
    _pressure = 0;
    _lastActivity.reset();
}

} // namespace hl2::protocol
