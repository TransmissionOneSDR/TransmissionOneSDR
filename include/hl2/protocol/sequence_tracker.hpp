#pragma once

#include <cstdint>

namespace hl2::protocol {

/// Counts the packets missing from a numbered stream.
class SequenceTracker {
public:
    /// How many packets were skipped just before this one. A late or repeated packet, and a stream that has started again,
    /// count as none.
    std::uint32_t Add(std::uint32_t number) noexcept {
        const std::uint32_t ahead = number - _next;   // wraps with the 32-bit counter
        if (_started && ahead >= kLargestGap) {
            if (_next - number <= kLateWindow) return 0;   // late or repeated: the expected number stays
            _started = false;                              // far from where it was: a new stream
        }
        const std::uint32_t lost = _started ? ahead : 0;
        _started = true;
        _next = number + 1;
        return lost;
    }

    void Reset() noexcept { _started = false; }

private:
    static constexpr std::uint32_t kLargestGap = 1u << 16;   // over 20 s of packets: a restart, not a loss
    static constexpr std::uint32_t kLateWindow = 64;

    std::uint32_t _next = 0;
    bool _started = false;
};

} // namespace hl2::protocol
