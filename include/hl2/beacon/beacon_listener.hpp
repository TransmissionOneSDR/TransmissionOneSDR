#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

#include "hl2/beacon/ncdxf.hpp"

// Automatic beacon listening (2026-10-22). One receiver can only be on one frequency at a time, so the listener steps through the
// chosen beacon frequencies one 10-second slot at a time (it asks for a retune at each slot boundary) and, from the receiver's
// signal readings during that slot, estimates whether the beacon on that frequency was heard. The beacon is on for the whole
// slot, keyed (callsign, then four dashes), so a heard beacon shows as a signal that rises well above its own quiet gaps; a
// slot with nothing but noise stays flat. This is a heuristic estimate, not a decode, and has not been checked on air.
namespace hl2::beacon {

struct BeaconResult {
    int frequencyIndex = 0;
    int beaconIndex = 0;
    int slot = 0;
    double peakDbm = -150.0;
    double floorDbm = -150.0;
    double riseDb = 0.0;      // peak above floor
    bool heard = false;
    double timeUnix = 0.0;    // end of the slot
};

class BeaconListener {
public:
    struct Update {
        std::optional<int> tuneToFrequencyIndex;   // retune the receiver to kFrequenciesHz[i] now
        std::optional<BeaconResult> result;        // a slot just finished
    };

    /// Which of the five frequencies to cycle through (all by default).
    void SetEnabledFrequencies(const std::array<bool, 5>& enabled) { _enabled = enabled; }
    void SetMinimumRiseDb(double riseDb) { _minRiseDb = riseDb; }

    void Start() {
        _running = true;
        _haveSlot = false;
        _samples.clear();
        _slotCounter = 0;
    }
    void Stop() {
        _running = false;
        _haveSlot = false;
        _samples.clear();
    }
    [[nodiscard]] bool Running() const noexcept { return _running; }
    /// Frequency index being listened to in the current slot, or -1.
    [[nodiscard]] int CurrentFrequencyIndex() const noexcept { return _running && _haveSlot ? _currentFrequency : -1; }

    /// Feed the time (UTC seconds) and the receiver's current signal level (dBm) a few times a second.
    Update Feed(double unixSeconds, double signalDbm) {
        Update out;
        if (!_running) return out;
        const int slot = SlotAt(unixSeconds);
        const long long slotNumber = static_cast<long long>(std::floor(unixSeconds / kSlotSeconds));
        if (!_haveSlot || slotNumber != _currentSlotNumber) {
            if (_haveSlot) out.result = Finish(unixSeconds);
            std::vector<int> choices;
            for (int f = 0; f < 5; ++f) {
                if (_enabled[static_cast<size_t>(f)]) choices.push_back(f);
            }
            if (choices.empty()) choices.push_back(0);
            _currentFrequency = choices[static_cast<size_t>(_slotCounter % static_cast<long long>(choices.size()))];
            ++_slotCounter;
            _currentSlot = slot;
            _currentSlotNumber = slotNumber;
            _haveSlot = true;
            _samples.clear();
            out.tuneToFrequencyIndex = _currentFrequency;
        }
        // let the receiver settle after the retune before trusting readings
        if (SecondsIntoSlot(unixSeconds) >= kSettleSeconds) _samples.push_back(signalDbm);
        return out;
    }

private:
    static constexpr double kSettleSeconds = 0.8;
    static constexpr size_t kMinSamples = 20;

    BeaconResult Finish(double unixSeconds) {
        BeaconResult r;
        r.frequencyIndex = _currentFrequency;
        r.slot = _currentSlot;
        r.beaconIndex = BeaconOnAir(_currentFrequency, _currentSlot);
        r.timeUnix = unixSeconds;
        if (_samples.size() < kMinSamples) return r;   // too little data to say anything
        // smooth over three readings so a single spike does not count
        std::vector<double> smooth;
        smooth.reserve(_samples.size());
        for (size_t i = 0; i + 2 < _samples.size(); ++i) smooth.push_back((_samples[i] + _samples[i + 1] + _samples[i + 2]) / 3.0);
        std::vector<double> sorted = smooth;
        std::sort(sorted.begin(), sorted.end());
        r.peakDbm = sorted.back();
        r.floorDbm = sorted[sorted.size() / 10];   // the quiet 10th percentile stands for the gaps between the keyed elements
        r.riseDb = r.peakDbm - r.floorDbm;
        r.heard = r.riseDb >= _minRiseDb;
        return r;
    }

    bool _running = false;
    bool _haveSlot = false;
    std::array<bool, 5> _enabled = {true, true, true, true, true};
    double _minRiseDb = 8.0;
    int _currentFrequency = 0;
    int _currentSlot = 0;
    long long _currentSlotNumber = 0;
    long long _slotCounter = 0;
    std::vector<double> _samples;
};

}  // namespace hl2::beacon
