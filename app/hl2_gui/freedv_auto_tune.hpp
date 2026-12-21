#pragma once

// Auto tune for the FreeDV Reporter (2026-12-18): when to follow a station that starts transmitting. No Qt, so it can be tested.

#include <cstdint>
#include <string>

namespace hl2::gui {

class FreeDvAutoTune {
public:
    static constexpr std::int64_t kStayMs = 10'000;   // after the followed station stops: its reply is usually on the same frequency
    static constexpr std::int64_t kHandsMs = 60'000;  // after the operator tunes by hand

    // Call every few seconds with what the VFO shows, so tuning by hand is noticed when it happens.
    void Watch(std::uint64_t vfoHz, std::int64_t nowMs) {
        if (_vfoHz != 0 && vfoHz != _vfoHz) {   // the operator moved: leave them there
            Reset();
            _heldUntilMs = nowMs + kHandsMs;
        }
        _vfoHz = vfoHz;
    }
    // A station started transmitting on stationHz while the VFO shows vfoHz. True = tune to it.
    bool KeyedUp(const std::string& sid, std::uint64_t stationHz, std::uint64_t vfoHz, std::int64_t nowMs) {
        Watch(vfoHz, nowMs);
        if (nowMs < _heldUntilMs) return false;
        if (!_sid.empty() && sid != _sid && (_talking || nowMs < _freeAtMs)) return false;
        _sid = sid;
        _talking = true;
        _vfoHz = stationHz;
        return true;
    }
    // The followed station stopped transmitting, or left.
    void Stopped(const std::string& sid, std::int64_t nowMs) {
        if (sid != _sid || !_talking) return;
        _talking = false;
        _freeAtMs = nowMs + kStayMs;
    }
    void Reset() { *this = FreeDvAutoTune{}; }

private:
    std::string _sid;
    bool _talking = false;
    std::int64_t _freeAtMs = 0;
    std::int64_t _heldUntilMs = 0;
    std::uint64_t _vfoHz = 0;   // where the VFO was last seen, or was just sent
};

} // namespace hl2::gui
