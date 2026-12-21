#pragma once

#include <chrono>
#include <functional>
#include <iomanip>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>

// Independent SWR safety layer for transmit. The thresholds and timings are this
// project's own conservative defaults (rationale on each constant below), and
// this monitor is FED an SWR reading rather than owning its own
// source. CORRECTION 2026-08-31: the claim this comment used to make here
// ("the HL2 itself has no reflected-power sensor") was WRONG - the HL2
// does have its own onboard forward/reflected bridge, now decoded via
// IqPacketParser::TryDecodeReflectedPowerRaw and computed via
// Hl2NativeSwrCalculator (this same directory). This monitor's own PTT-
// safety trip logic is deliberately UNCHANGED and stays scoped to
// whatever SWR reading its caller feeds Evaluate() with (today: the
// external Juma amplifier's own bridge, downstream of the amp, the
// physically correct point to protect THAT amp from) - it was never
// hardwired to a specific source, just fed one by its caller, so nothing
// here needs to change to eventually ALSO protect against a bad match at
// the HL2's own RF output (upstream of the amp) via a second monitor
// instance fed the new Hl2Native reading instead/in addition - not wired
// up as of this correction, still an open decision for whoever wires
// PA-protection UI.
namespace hl2::protocol {

class SwrTripMonitor {
public:
    using Clock = std::function<std::chrono::steady_clock::time_point()>;

    /// Default trip ratio for normal transmit (MOX): a 2.5:1 mismatch held for half a second is well beyond an
    /// ordinary antenna and worth stopping for, while brief spikes (key clicks, relays settling) are ignored.
    static constexpr double DefaultSwrTripThresholdMox = 2.5;
    /// TUNE uses a much looser fixed ratio: an antenna tuner passes through high SWR while it searches.
    static constexpr double SwrTripThresholdTun = 6.0;
    /// How long SWR must stay above the threshold before the monitor trips.
    static constexpr std::chrono::milliseconds SwrTripDuration{500};
    /// Start-up grace after keying, so relays and the antenna can settle before SWR is judged
    /// (a little longer for TUNE, where a tuner may be moving).
    static constexpr std::chrono::milliseconds SwrStartupGraceMox{300};
    static constexpr std::chrono::milliseconds SwrStartupGraceTun{500};

    explicit SwrTripMonitor(Clock clock = nullptr)
        : _clock(clock ? std::move(clock) : []() { return std::chrono::steady_clock::now(); }) {}

    /// MOX (normal PTT) trip ratio - operator-adjustable. TUN's own
    /// threshold stays fixed at SwrTripThresholdTun (deliberately looser for
    /// tuning, see above).
    /// Safe to change live, including mid-transmission.
    [[nodiscard]] double SwrTripThresholdMoxValue() const {
        std::lock_guard lock(_mutex);
        return _swrTripThresholdMox;
    }
    void SetSwrTripThresholdMox(double value) {
        std::lock_guard lock(_mutex);
        _swrTripThresholdMox = value;
    }

    void OnTxStarted(bool isTune) {
        std::lock_guard lock(_mutex);
        _keyedAt = _clock();
        _isTune = isTune;
        _swrAboveThresholdSince.reset();
    }

    void OnTxStopped() {
        std::lock_guard lock(_mutex);
        _keyedAt.reset();
        _swrAboveThresholdSince.reset();
    }

    /// Call periodically (e.g. once per tick) with the latest SWR reading,
    /// or nullopt if none is currently available (never trips in that
    /// case). Returns a human-readable trip reason once the threshold has
    /// been exceeded for the full sustain window, else nullopt. Resets its
    /// own "above threshold since" state once tripped or once SWR drops
    /// back down, so a single sustained excursion can only trip once per
    /// key-up.
    [[nodiscard]] std::optional<std::string> Evaluate(std::optional<double> swr) {
        std::lock_guard lock(_mutex);
        if (!_keyedAt || !swr) return std::nullopt;

        auto now = _clock();
        auto threshold = _isTune ? SwrTripThresholdTun : _swrTripThresholdMox;
        auto grace = _isTune ? SwrStartupGraceTun : SwrStartupGraceMox;

        if (now - *_keyedAt < grace) {
            _swrAboveThresholdSince.reset();
            return std::nullopt;
        }

        if (*swr <= threshold) {
            _swrAboveThresholdSince.reset();
            return std::nullopt;
        }

        if (!_swrAboveThresholdSince) _swrAboveThresholdSince = now;
        if (now - *_swrAboveThresholdSince < SwrTripDuration) return std::nullopt;

        _swrAboveThresholdSince.reset();
        std::ostringstream oss;
        oss << "SWR " << std::fixed << std::setprecision(1) << *swr << ":1 sustained >"
            << SwrTripDuration.count() << "ms - dropped TX to protect PA";
        return oss.str();
    }

private:
    Clock _clock;
    mutable std::mutex _mutex;
    double _swrTripThresholdMox = DefaultSwrTripThresholdMox;
    std::optional<std::chrono::steady_clock::time_point> _keyedAt;
    bool _isTune = false;
    std::optional<std::chrono::steady_clock::time_point> _swrAboveThresholdSince;
};

} // namespace hl2::protocol
