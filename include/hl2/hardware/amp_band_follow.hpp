#pragma once

#include <cstdint>
#include <optional>

#include "hl2/hardware/antenna_band_mapper.hpp"

// Keeps the amplifier on the radio's transmit band (2026-12-05: on 11 m the JUMA's own frequency sensing moved it to 24 MHz during a
// two-tone test, so the amplifier is left on manual band selection and the program sets it). Pure, unit-tested.
namespace hl2::hardware {

/// The amplifier band (1 = 160 m .. 9 = 10 m) for a transmit frequency. 11 m uses the 10 m filter, the amplifier having none of its
/// own. 0 outside those ranges: the amplifier is then left as it is.
[[nodiscard]] inline int AmplifierBandForHz(uint32_t freqHz) {
    const int band = FreqHzToBand(freqHz);
    return band == 10 ? 9 : band;
}

/// True when keying on txHz would drive an amplifier in operate that is set to another band. False where either band is unknown.
[[nodiscard]] inline bool AmplifierWouldBeOnWrongBand(bool operating, uint32_t txHz, int reported) {
    const int wanted = AmplifierBandForHz(txHz);
    return operating && wanted > 0 && reported > 0 && wanted != reported;
}

/// Decides when to send a band. It waits for the wanted band to hold still (tuning across bands does not click the relays), sends
/// at most kMaxTries times, and then reports a mismatch instead of sending for ever.
class AmplifierBandFollower {
public:
    static constexpr std::int64_t kSettleMs = 600;
    static constexpr std::int64_t kRetryMs = 2000;   // the amplifier reports a change after two status readings, 0.3 s apart
    static constexpr int kMaxTries = 3;

    /// wanted: AmplifierBandForHz; reported: the band the amplifier says it is on (0 = not said yet); blocked: transmitting.
    /// Returns the band to send now, if any.
    [[nodiscard]] std::optional<int> Update(int wanted, int reported, bool blocked, std::int64_t nowMs) {
        if (wanted <= 0 || reported <= 0) {
            Reset();
            return std::nullopt;
        }
        if (wanted != _wanted) {
            _wanted = wanted;
            _wantedSinceMs = nowMs;
            _tries = 0;
        }
        if (reported != _reported) {   // it moved: try again
            _reported = reported;
            _tries = 0;
        }
        if (reported == wanted) {
            _tries = 0;
            _failed = false;
            return std::nullopt;
        }
        if (_tries == 0) _failed = false;
        if (blocked || nowMs - _wantedSinceMs < kSettleMs) return std::nullopt;
        if (_tries > 0 && nowMs - _sentAtMs < kRetryMs) return std::nullopt;
        if (_tries >= kMaxTries) {
            _failed = true;
            return std::nullopt;
        }
        ++_tries;
        _sentAtMs = nowMs;
        return wanted;
    }

    /// The amplifier did not take the band: it is on another one than the radio needs.
    [[nodiscard]] bool Failed() const { return _failed; }

    void Reset() { *this = AmplifierBandFollower{}; }

private:
    int _wanted = 0;
    int _reported = 0;
    int _tries = 0;
    bool _failed = false;
    std::int64_t _wantedSinceMs = 0;
    std::int64_t _sentAtMs = 0;
};

} // namespace hl2::hardware
