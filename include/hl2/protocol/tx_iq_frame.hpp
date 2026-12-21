#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

// Packing of transmit I/Q samples for the Hermes Lite 2's PC-to-radio stream. This project's own implementation,
// rewritten 2026-09-25 from a description of the OpenHPSDR protocol 1 transmit sample area (a public wire format).
//
// The sample area is a run of fixed 8-byte records, one per output sample:
//
//     bytes 0-1  left audio word   } unused for transmit on the Hermes Lite 2 - always sent as zero
//     bytes 2-3  right audio word  }
//     bytes 4-5  I sample          signed 16-bit, big-endian (high byte first)
//     bytes 6-7  Q sample          signed 16-bit, big-endian
//
// Conversion from WDSP's float output: each value is limited to [-1.0, 1.0] (so a clipped float can never wrap into
// wildly wrong bytes; a NaN is sent as silence rather than as undefined garbage), scaled by 32767 and rounded to the
// nearest integer. Finally bit 0 of the LOW byte of each I and Q word is forced to 0: the Hermes Lite 2 firmware
// treats that bit as a control flag (the CWX workaround), so a stray 1 there would be misread. The cost is well
// below the noise floor (about -96 dBFS) and inaudible.
namespace hl2::protocol {

class TxIqFrame {
public:
    /// Size of one output record in the stream.
    static constexpr int BytesPerSlot = 8;

    /// Packs equal-length I and Q blocks into a fresh byte vector (see the layout above). Throws
    /// std::invalid_argument if the two blocks differ in length.
    [[nodiscard]] static std::vector<uint8_t> Pack(std::span<const float> iSamples, std::span<const float> qSamples) {
        std::vector<uint8_t> bytes;
        PackInto(iSamples, qSamples, bytes);
        return bytes;
    }

    /// Same as Pack(), but writes into a caller-owned vector so the real-time transmit path (about 750 calls a
    /// second) can reuse one buffer instead of allocating each time (2026-09-13 performance fix). `bytes` is
    /// resized to fit - no reallocation once it has enough capacity. The transmit frame sender copies the bytes
    /// synchronously, so the buffer may be reused as soon as that call returns.
    static void PackInto(std::span<const float> iSamples, std::span<const float> qSamples, std::vector<uint8_t>& bytes) {
        if (iSamples.size() != qSamples.size())
            throw std::invalid_argument("I and Q sample arrays must be the same length.");

        bytes.assign(iSamples.size() * static_cast<size_t>(BytesPerSlot), 0); // audio words stay zero
        uint8_t* record = bytes.data();
        for (size_t n = 0; n < iSamples.size(); ++n, record += BytesPerSlot) {
            StoreBigEndian16(record + kIOffset, ToTxWord(iSamples[n]));
            StoreBigEndian16(record + kQOffset, ToTxWord(qSamples[n]));
        }
    }

    /// CW transmit: as PackInto, with `cwKey[n]` (non-zero = key down) written into the flag bit of record n - bit 0 of the low byte of
    /// both its I and Q words, the bit the radio reads as the CW key. `cwKey` must be as long as the sample blocks.
    static void PackIntoWithCwKey(std::span<const float> iSamples, std::span<const float> qSamples, std::span<const uint8_t> cwKey,
                                  std::vector<uint8_t>& bytes) {
        if (cwKey.size() != iSamples.size()) throw std::invalid_argument("The key array must be as long as the sample arrays.");
        PackInto(iSamples, qSamples, bytes);
        uint8_t* record = bytes.data();
        for (size_t n = 0; n < iSamples.size(); ++n, record += BytesPerSlot) {
            if (cwKey[n] == 0) continue;
            record[kIOffset + 1] |= 1u;
            record[kQOffset + 1] |= 1u;
        }
    }

private:
    static constexpr size_t kIOffset = 4; // I word position within a record
    static constexpr size_t kQOffset = 6; // Q word position within a record

    /// Float sample -> 16-bit transmit word (two's complement), with the firmware's flag bit cleared.
    static uint16_t ToTxWord(float sample) {
        if (std::isnan(sample)) return 0;
        const float limited = std::clamp(sample, -1.0f, 1.0f);
        const auto value = static_cast<int16_t>(std::lround(limited * 32767.0f));
        return static_cast<uint16_t>(static_cast<uint16_t>(value) & 0xFFFEu);
    }

    static void StoreBigEndian16(uint8_t* dst, uint16_t word) {
        dst[0] = static_cast<uint8_t>(word >> 8);
        dst[1] = static_cast<uint8_t>(word & 0xFFu);
    }
};

} // namespace hl2::protocol
