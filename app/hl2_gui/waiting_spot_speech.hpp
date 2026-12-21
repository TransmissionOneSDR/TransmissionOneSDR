#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

// A DX spot waiting for its turn to be spoken (2026-11-28, user: "the speak spots does not always speak the spots"). A spot that
// came while another was being spoken, or inside the minimum gap, used to be dropped for good. Now the newest one waits and is
// spoken next; a newer one takes its place (user: "Only the newest one"), and one that has waited too long is old news.
namespace hl2::gui {

struct SpotToSpeak {
    std::string call;
    double freqKhz = 0.0;
    std::string mode;
    std::string spotter;
    std::string band;
};

class WaitingSpotSpeech {
public:
    static constexpr int64_t kMaxWaitMs = 60 * 1000;

    void Offer(SpotToSpeak spot, int64_t nowMs) {
        _spot = std::move(spot);
        _sinceMs = nowMs;
    }

    /// The waiting spot, once: when nothing stops speech and at least gapMs has passed since the last announcement began.
    /// While it cannot be spoken it stays waiting, until it is kMaxWaitMs old.
    [[nodiscard]] std::optional<SpotToSpeak> Take(int64_t nowMs, int64_t lastStartMs, int64_t gapMs, bool busy) {
        if (_spot && nowMs - _sinceMs > kMaxWaitMs) _spot.reset();
        if (!_spot || busy || nowMs - lastStartMs < gapMs) return std::nullopt;
        return std::exchange(_spot, std::nullopt);
    }

    [[nodiscard]] bool Waiting() const { return _spot.has_value(); }
    void Clear() { _spot.reset(); }

private:
    std::optional<SpotToSpeak> _spot;
    int64_t _sinceMs = 0;
};

} // namespace hl2::gui
