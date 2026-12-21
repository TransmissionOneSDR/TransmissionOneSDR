#pragma once

#include <cstdint>
#include <optional>
#include <vector>

// "Next / previous" for station hardware driven from a single button (MIDI, 2026-11-30). Pure, unit-tested.
namespace hl2::hardware {

/// The port a Next (direction +1) or Previous (-1) press goes to, wrapping round the ends. With no port selected, Next goes to
/// the first and Previous to the last. nullopt when there is nowhere else to go: choosing the port that is already selected
/// would switch it off.
[[nodiscard]] inline std::optional<int> StepAntennaPort(const std::vector<bool>& states, int direction) {
    const int count = static_cast<int>(states.size());
    if (count == 0 || (direction != 1 && direction != -1)) return std::nullopt;
    for (int active = 0; active < count; ++active) {
        if (!states[static_cast<size_t>(active)]) continue;
        const int next = (active + direction + count) % count;
        if (states[static_cast<size_t>(next)]) return std::nullopt;
        return next;
    }
    return direction > 0 ? 0 : count - 1;
}

/// The port a "go to this antenna" press sends. nullopt when the switch has no such port, or it is selected already: the
/// switch's command is a toggle, so sending it again would switch that antenna off.
[[nodiscard]] inline std::optional<int> DirectAntennaPort(const std::vector<bool>& states, int wanted) {
    if (wanted < 0 || wanted >= static_cast<int>(states.size()) || states[static_cast<size_t>(wanted)]) return std::nullopt;
    return wanted;
}

/// The amplifier band (1 = 160 m .. 9 = 10 m) one step up or down from the one it reports. nullopt at either end (no wrapping from
/// 10 m round to 160 m) and when the amplifier has not said which band it is on.
[[nodiscard]] inline std::optional<int> StepAmplifierBand(int current, int direction) {
    if (current < 1 || current > 9 || (direction != 1 && direction != -1)) return std::nullopt;
    const int next = current + direction;
    if (next < 1 || next > 9) return std::nullopt;
    return next;
}

/// The switch's only command is a TOGGLE, and it takes a moment to report the result. A second Next press before then would work
/// out the same port again and switch it off, so stepping waits until the last chosen port shows as selected. It gives up waiting
/// after kGiveUpMs, in case that report never comes.
class AntennaStepGate {
public:
    static constexpr std::int64_t kGiveUpMs = 3000;

    [[nodiscard]] bool Waiting(const std::vector<bool>& states, std::int64_t nowMs) const {
        if (_port < 0 || nowMs - _sentAtMs >= kGiveUpMs) return false;
        return _port >= static_cast<int>(states.size()) || !states[static_cast<size_t>(_port)];
    }
    void Sent(int port, std::int64_t nowMs) {
        _port = port;
        _sentAtMs = nowMs;
    }

private:
    int _port = -1;
    std::int64_t _sentAtMs = 0;
};

/// The heading one Turn Right (direction +1) or Turn Left (-1) press goes to. It stops at 0 and 359 and never wraps round north:
/// many rotators have their end stop there, and "one step further" would send them almost a whole turn the other way.
/// nullopt when already at that end, or for a step that is not 1..180 degrees.
[[nodiscard]] inline std::optional<int> StepRotatorHeading(int fromDeg, int stepDeg, int direction) {
    if (fromDeg < 0 || fromDeg > 360 || stepDeg < 1 || stepDeg > 180 || (direction != 1 && direction != -1)) return std::nullopt;
    const int from = fromDeg > 359 ? 359 : fromDeg;
    int next = from + direction * stepDeg;
    if (next < 0) next = 0;
    if (next > 359) next = 359;
    if (next == from) return std::nullopt;
    return next;
}

/// Where the next step starts from. Quick presses add up (from the heading just asked for, not from where the aerial has got to).
/// After a pause, a stop, or a heading chosen some other way, a step starts from where the aerial really points.
class RotatorStepMemory {
public:
    static constexpr std::int64_t kAddUpMs = 2000;

    [[nodiscard]] int From(int azimuthDeg, int commandedDeg, std::int64_t nowMs) const {
        return (_target >= 0 && commandedDeg == _target && nowMs - _sentAtMs < kAddUpMs) ? _target : azimuthDeg;
    }
    void Sent(int target, std::int64_t nowMs) {
        _target = target;
        _sentAtMs = nowMs;
    }
    void Clear() { _target = -1; }

private:
    int _target = -1;
    std::int64_t _sentAtMs = 0;
};

} // namespace hl2::hardware
