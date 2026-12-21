#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

// See this file's own
// remarks for why this exists (WDSP's fixed TX buffer size doesn't divide
// evenly into the wire's fixed 126-sample chunk size, so leftover bytes
// genuinely need to carry over between calls).
namespace hl2::protocol {

/// Reconciles WDSP's TX buffer size with the wire's fixed 126-sample
/// (1008-byte) chunk size. NOT thread-safe by design - intended to be
/// driven entirely from one dedicated TX thread. Pure chunking logic
/// only - no socket/timing concerns of its
/// own; the caller owns pacing each yielded chunk to
/// RadioSession::SendTxChunk at the real wire cadence the radio expects.
class TxFrameSender {
public:
    /// 126 samples x 8 bytes/sample - matches MetisEndpointFrame's own
    /// SampleAreaLength (504 bytes/chunk) x 2 chunks/frame exactly.
    static constexpr size_t ChunkBytes = 1008;

    /// Number of bytes currently buffered but not yet enough for a full chunk.
    [[nodiscard]] size_t PendingCount() const noexcept { return _pending.size(); }

    /// Buffers packed TX bytes (TxIqFrame::Pack's own output - always a
    /// whole multiple of 8, one sample slot) for chunking.
    void Push(std::span<const uint8_t> packedBytes) {
        if (packedBytes.size() % 8 != 0)
            throw std::invalid_argument("Packed TX bytes must be a whole multiple of 8 (one sample slot).");
        _pending.insert(_pending.end(), packedBytes.begin(), packedBytes.end());
    }

    /// Drains as many complete ChunkBytes-length wire chunks as are
    /// currently available. Leftover bytes (fewer than one full chunk)
    /// stay buffered for the next call - never dropped, never padded.
    [[nodiscard]] std::vector<std::vector<uint8_t>> DrainReadyChunks() {
        std::vector<std::vector<uint8_t>> chunks;
        while (_pending.size() >= ChunkBytes) {
            std::vector<uint8_t> chunk(_pending.begin(), _pending.begin() + ChunkBytes);
            _pending.erase(_pending.begin(), _pending.begin() + ChunkBytes);
            chunks.push_back(std::move(chunk));
        }
        return chunks;
    }

    /// Drains exactly ONE ready chunk if available, leaving any further
    /// ready chunks queued for the next call - added 2026-08-08 for the
    /// real jitter-buffer sender pacer (see MainWindow::TxSenderLoop's own
    /// remarks), which needs to release chunks to the wire one at a time
    /// at a steady real-time cadence, not dump every currently-ready chunk
    /// from a producer burst all at once the way `DrainReadyChunks` does.
    /// Deliberately a separate method rather than changing
    /// `DrainReadyChunks`'s own existing all-at-once behavior/tests.
    [[nodiscard]] std::optional<std::vector<uint8_t>> DrainOneChunk() {
        if (_pending.size() < ChunkBytes) return std::nullopt;
        std::vector<uint8_t> chunk(_pending.begin(), _pending.begin() + ChunkBytes);
        _pending.erase(_pending.begin(), _pending.begin() + ChunkBytes);
        return chunk;
    }

private:
    std::deque<uint8_t> _pending;
};

} // namespace hl2::protocol
