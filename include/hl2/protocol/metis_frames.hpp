#pragma once

#include "command_control_frame.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

// See this file's own remarks for the full
// confidence/verification history of this framing (Milestone 0's real
// finding: streaming needed the separate start/stop 0x04 command below).
namespace hl2::protocol {

/// Builds the Metis "start/stop I/O" command packet - distinct from the
/// ongoing C&C-carrying data frames MetisEndpointFrame builds.
class MetisStartStopFrame {
public:
    static constexpr int FrameLength = 64;

    enum class Streams : uint8_t {
        None = 0,
        Iq = 1 << 0,
        Wideband = 1 << 1,
    };

    [[nodiscard]] static std::vector<uint8_t> Build(Streams streams) {
        std::vector<uint8_t> frame(FrameLength, 0);
        frame[0] = 0xEF;
        frame[1] = 0xFE;
        frame[2] = 0x04; // start/stop I/O command, distinct from 0x01 (data) and 0x02 (discovery)
        frame[3] = static_cast<uint8_t>(streams);
        return frame;
    }
};

[[nodiscard]] constexpr MetisStartStopFrame::Streams operator|(MetisStartStopFrame::Streams a, MetisStartStopFrame::Streams b) {
    return static_cast<MetisStartStopFrame::Streams>(static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
}

/// Builds the outgoing (PC-to-radio) Metis UDP frame that carries a C&C
/// register write and (when transmitting) TX sample data.
/// 1032-byte total, 8-byte Metis
/// header + two 512-byte USB-frame-emulation chunks, each starting with
/// three 0x7F sync bytes then the 5-byte C0-C4 control field, then 504
/// bytes of sample data.
class MetisEndpointFrame {
public:
    static constexpr int FrameLength = 1032;

    /// Builds one outgoing frame carrying a single C&C register write in the
    /// first of its two 512-byte chunks (the second chunk repeats the same
    /// write - a deliberate simplification).
    [[nodiscard]] static std::vector<uint8_t> Build(
        const CommandControlFrame::Frame& commandControl, std::span<const uint8_t> txSamples = {}) {
        std::vector<uint8_t> frame(FrameLength, 0);
        frame[0] = 0xEF;
        frame[1] = 0xFE;
        frame[2] = 0x01; // "data endpoint" frame, as distinct from discovery's 0x02
        frame[3] = 0x02; // endpoint number - the main IQ/audio data endpoint

        auto seq = _sequence.fetch_add(1, std::memory_order_relaxed);
        frame[4] = static_cast<uint8_t>(seq >> 24);
        frame[5] = static_cast<uint8_t>(seq >> 16);
        frame[6] = static_cast<uint8_t>(seq >> 8);
        frame[7] = static_cast<uint8_t>(seq);

        WriteChunk(frame, HeaderLength, commandControl, txSamples);
        auto secondChunkSamples = txSamples.size() > 0
            ? txSamples.subspan(std::min(txSamples.size(), static_cast<size_t>(SampleAreaLength)))
            : std::span<const uint8_t>{};
        WriteChunk(frame, HeaderLength + ChunkLength, commandControl, secondChunkSamples);

        return frame;
    }

private:
    static constexpr int HeaderLength = 8;
    static constexpr int ChunkLength = 512;
    static constexpr int SyncBytesPerChunk = 3;
    static constexpr int SampleAreaLength = ChunkLength - SyncBytesPerChunk - CommandControlFrame::FrameLength;

    static inline std::atomic<uint32_t> _sequence{0};

    static void WriteChunk(
        std::vector<uint8_t>& frame, int offset, const CommandControlFrame::Frame& commandControl,
        std::span<const uint8_t> samples) {
        frame[static_cast<size_t>(offset)] = 0x7F;
        frame[static_cast<size_t>(offset) + 1] = 0x7F;
        frame[static_cast<size_t>(offset) + 2] = 0x7F;
        std::copy(commandControl.begin(), commandControl.end(), frame.begin() + offset + SyncBytesPerChunk);

        auto sampleAreaStart = static_cast<size_t>(offset + SyncBytesPerChunk + CommandControlFrame::FrameLength);
        auto toCopy = std::min(samples.size(), static_cast<size_t>(SampleAreaLength));
        if (toCopy > 0)
            std::copy_n(samples.begin(), toCopy, frame.begin() + static_cast<std::ptrdiff_t>(sampleAreaStart));
        // Remaining bytes stay zero-filled (dummy TX data) - real TX sample
        // packing is a later phase.
    }
};

} // namespace hl2::protocol
