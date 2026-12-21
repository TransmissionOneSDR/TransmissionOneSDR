#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

// See this file's own
// extensive remarks for the full hardware-verification history of every
// decode here (the 2026-07-16 3+3+2 byte layout correction in particular).
namespace hl2::protocol {

/// One decoded I/Q sample pair, normalized to [-1.0, 1.0].
struct IqSample {
    float I;
    float Q;
};

class IqPacketParser {
public:
    static constexpr int FrameLength = 1032;

    [[nodiscard]] static bool LooksLikeValidFrame(std::span<const uint8_t> buffer) {
        return buffer.size() == FrameLength && buffer[0] == 0xEF && buffer[1] == 0xFE && buffer[2] == 0x01;
    }

    /// The packet number of an IQ frame (endpoint 6), which the radio counts up by one for each packet it sends.
    [[nodiscard]] static std::optional<std::uint32_t> TryDecodeIqSequence(std::span<const uint8_t> buffer) {
        if (!LooksLikeValidFrame(buffer) || buffer[3] != 0x06) return std::nullopt;
        return (std::uint32_t{buffer[4]} << 24) | (std::uint32_t{buffer[5]} << 16) | (std::uint32_t{buffer[6]} << 8) | std::uint32_t{buffer[7]};
    }

    /// Decodes both 512-byte chunks' worth of I/Q samples. Returns an empty
    /// vector rather than throwing if the buffer doesn't look like a valid
    /// frame - callers should check LooksLikeValidFrame separately if they
    /// need to distinguish "empty" from "malformed".
    [[nodiscard]] static std::vector<IqSample> Decode(std::span<const uint8_t> buffer) {
        std::vector<IqSample> samples;
        if (!LooksLikeValidFrame(buffer)) return samples;

        samples.reserve(2 * ((ChunkLength - SampleAreaStart) / BytesPerSample));   // once, not as it grows: this runs for every packet
        DecodeChunk(buffer.subspan(HeaderLength, ChunkLength), samples);
        DecodeChunk(buffer.subspan(HeaderLength + ChunkLength, ChunkLength), samples);
        return samples;
    }

    /// Scans both chunks' 5-byte C&C-echo header for the HL2's own onboard
    /// forward-power sensor reading, register RADDR=0x01. A null return
    /// means "not present in this particular frame" (the radio round-robins
    /// which status register it echoes), not "confirmed zero" - callers
    /// should keep the last non-null value between updates.
    [[nodiscard]] static std::optional<int> TryDecodeForwardPowerRaw(std::span<const uint8_t> buffer) {
        if (!LooksLikeValidFrame(buffer)) return std::nullopt;

        std::optional<int> found;
        if (auto v0 = TryDecodeChunkForwardPower(buffer.subspan(HeaderLength, ChunkLength))) found = v0;
        if (auto v1 = TryDecodeChunkForwardPower(buffer.subspan(HeaderLength + ChunkLength, ChunkLength))) found = v1;
        return found;
    }

    /// Scans both chunks' 5-byte C&C-echo header for the HL2's own onboard
    /// REFLECTED/reverse-power sensor reading, register RADDR=0x02 (C0
    /// sub-index 0x10, i.e. (c0 & 0xF8) == 0x10 - matches every low-3-bit
    /// status-flag variant, not just the exact byte 0x10 - see this file's
    /// own TryDecodeChunkReflectedPower for why the raddr-nibble check
    /// already covers this).
    ///
    /// BYTE-POSITION BUG FIXED 2026-09-01 (real hardware test, this
    /// session): the original 2026-08-31 implementation read C3,C4 for
    /// this value, on the WRONG assumption that C1-C4 formed a single
    /// 32-bit field shared with forward power. Live packet captures (this
    /// app AND a known-good reference session, same physical radio, tshark)
    /// showed C3,C4 under this register never responding to TX/SWR state
    /// at all - traced to that reference implementation's own real source
    /// (its HL2-specific fork, which adds HL2 support a mainline release
    /// lacks - see the project's standing rule on this): `case 0x10:
    /// rev_power = (C1<<8)|C2; ... user_adc0 (AIN3, "MKII PA Volts") =
    /// (C3<<8)|C4;` - this register packs TWO INDEPENDENT 16-bit readings,
    /// not one 32-bit one. C3,C4 was silently reading AIN3 PA-volts, not
    /// the reflected-power sensor at all. C1,C2 is the real `rev_power`/
    /// AIN2 reading, confirmed via a real reference session reading the
    /// same hardware and reporting a genuine 1.2:1 SWR.
    /// Forward power (TryDecodeForwardPowerRaw, RADDR=1/C0 sub-index 0x08)
    /// was independently confirmed CORRECT against the same source
    /// (`fwd_power` really is C3,C4 there - case 0x08 has exciter_power in
    /// C1,C2 and fwd_power in C3,C4, so the "one 32-bit field" assumption
    /// happened to work for forward power by coincidence, just not for
    /// reflected power's own, differently-laid-out register).
    ///
    /// Same "not present this frame" null-means-absent caveat as
    /// TryDecodeForwardPowerRaw - callers should keep the last non-null
    /// value between updates (this app's own callers additionally run it
    /// through a peak-hold-with-decay filter matching a known-good
    /// reference implementation's own PeakRevPower/PeakFwdPower - see
    /// MainWindow's own remarks). Deliberately
    /// distinct from any Juma-amplifier-sourced reading elsewhere in this
    /// app (see SwrTripMonitor's own remarks) - this is the HL2 board's OWN
    /// sensor, upstream of any external amp.
    [[nodiscard]] static std::optional<int> TryDecodeReflectedPowerRaw(std::span<const uint8_t> buffer) {
        if (!LooksLikeValidFrame(buffer)) return std::nullopt;

        std::optional<int> found;
        if (auto v0 = TryDecodeChunkReflectedPower(buffer.subspan(HeaderLength, ChunkLength))) found = v0;
        if (auto v1 = TryDecodeChunkReflectedPower(buffer.subspan(HeaderLength + ChunkLength, ChunkLength))) found = v1;
        return found;
    }

    /// Scans both chunks for RADDR=0x00's ADC0 overload flag. Same "not
    /// present this frame" caveat as TryDecodeForwardPowerRaw.
    [[nodiscard]] static std::optional<bool> TryDecodeAdcOverload(std::span<const uint8_t> buffer) {
        if (!LooksLikeValidFrame(buffer)) return std::nullopt;

        std::optional<bool> found;
        if (auto v0 = TryDecodeChunkAdcOverload(buffer.subspan(HeaderLength, ChunkLength))) found = v0;
        if (auto v1 = TryDecodeChunkAdcOverload(buffer.subspan(HeaderLength + ChunkLength, ChunkLength))) found = v1;
        return found;
    }

    /// Scans for the radio's own hardware PTT input line - stamped into C0's
    /// low bit on EVERY status frame unconditionally (no ACK/RADDR gating -
    /// a real bug in an earlier implementation gated this incorrectly).
    [[nodiscard]] static std::optional<bool> TryDecodeHardwarePtt(std::span<const uint8_t> buffer) {
        if (!LooksLikeValidFrame(buffer)) return std::nullopt;
        return TryDecodeChunkHardwarePtt(buffer.subspan(HeaderLength + ChunkLength, ChunkLength));
    }

    /// Scans both chunks for an HL2 IO Board I2C response (ACK bit set).
    /// Returns the 4 raw response bytes (C1-C4), or nullopt if neither
    /// chunk carries one this frame.
    [[nodiscard]] static std::optional<std::array<uint8_t, 4>> TryDecodeI2CResponse(std::span<const uint8_t> buffer) {
        if (!LooksLikeValidFrame(buffer)) return std::nullopt;

        if (auto c0 = TryDecodeChunkI2CResponse(buffer.subspan(HeaderLength, ChunkLength))) return c0;
        return TryDecodeChunkI2CResponse(buffer.subspan(HeaderLength + ChunkLength, ChunkLength));
    }

    /// Decodes both chunks for N simultaneously active receivers (register
    /// 0x00's receiver-count field). Deliberately independent of Decode()
    /// above - the single-receiver path
    /// stays byte-for-byte untouched regardless of this.
    /// Returns one vector per receiver, indexed 0..receiverCount-1 (0 = RX1).
    [[nodiscard]] static std::vector<std::vector<IqSample>> DecodeMultiReceiver(
        std::span<const uint8_t> buffer, int receiverCount) {
        if (receiverCount < 1 || receiverCount > 4)
            throw std::out_of_range("receiverCount must be 1-4 (this project's multi-receiver scope cap)");

        std::vector<std::vector<IqSample>> perReceiver(static_cast<size_t>(receiverCount));

        if (LooksLikeValidFrame(buffer)) {
            const size_t groups = (ChunkLength - SampleAreaStart) / (static_cast<size_t>(receiverCount) * 6 + 2);
            for (auto& samples : perReceiver) samples.reserve(2 * groups);
            DecodeChunkMultiReceiver(buffer.subspan(HeaderLength, ChunkLength), receiverCount, perReceiver);
            DecodeChunkMultiReceiver(buffer.subspan(HeaderLength + ChunkLength, ChunkLength), receiverCount, perReceiver);
        }

        return perReceiver;
    }

private:
    static constexpr int HeaderLength = 8;
    static constexpr int ChunkLength = 512;
    static constexpr int SyncBytesPerChunk = 3;
    static constexpr int SampleAreaStart = SyncBytesPerChunk + 5; // sync bytes + C&C-echo field
    static constexpr int BytesPerSample = 8; // 3 bytes I + 3 bytes Q + 2 bytes mic (unused here)
    static constexpr double FullScale24Bit = 8388607.0; // 2^23 - 1: full scale of a signed 24-bit sample

    static void DecodeChunk(std::span<const uint8_t> chunk, std::vector<IqSample>& samples) {
        auto sampleArea = chunk.subspan(SampleAreaStart);
        auto count = sampleArea.size() / BytesPerSample;
        for (size_t i = 0; i < count; i++) {
            auto offset = i * BytesPerSample;
            auto iRaw = Read24BitSigned(sampleArea.subspan(offset, 3));
            auto qRaw = Read24BitSigned(sampleArea.subspan(offset + 3, 3));
            // Bytes offset+6/+7 are the mic/line sample - not consumed here (RX-only, for now).
            samples.push_back(IqSample{
                static_cast<float>(iRaw / FullScale24Bit),
                static_cast<float>(qRaw / FullScale24Bit)});
        }
    }

    static int Read24BitSigned(std::span<const uint8_t> threeBytes) {
        // MSB-first, sign-extend from bit 23: the first byte is cast to a
        // signed value BEFORE shifting, so its sign bit fills the upper bits.
        int value = static_cast<int>(static_cast<int8_t>(threeBytes[0])) << 16;
        value |= threeBytes[1] << 8;
        value |= threeBytes[2];
        return value;
    }

    static std::optional<int> TryDecodeChunkForwardPower(std::span<const uint8_t> chunk) {
        auto c0 = chunk[3];
        auto ack = (c0 >> 7) & 1;
        auto raddr = (c0 >> 3) & 0xF;
        if (ack != 0 || raddr != 1) return std::nullopt;

        // Real reference-implementation source (networkproto1.c, case 0x08): this register
        // packs TWO independent 16-bit readings, not one 32-bit field -
        // C1,C2 = exciter_power (AIN5, drive level - not decoded by this
        // app), C3,C4 = fwd_power (AIN1, the real PA-coupler forward power,
        // what this function returns). See TryDecodeChunkReflectedPower's
        // own remarks for the sibling register that DIDN'T fit this
        // "C3,C4 is the reading" pattern - confirmed real 2026-09-01.
        auto c3 = chunk[6];
        auto c4 = chunk[7];
        return (c3 << 8) | c4;
    }

    static std::optional<int> TryDecodeChunkReflectedPower(std::span<const uint8_t> chunk) {
        auto c0 = chunk[3];
        auto ack = (c0 >> 7) & 1;
        auto raddr = (c0 >> 3) & 0xF;
        if (ack != 0 || raddr != 2) return std::nullopt;

        // BUG FIXED 2026-09-01 (see TryDecodeReflectedPowerRaw's own
        // top-of-function remarks for the full real-hardware-verified
        // story) - this register ALSO packs two independent 16-bit
        // readings (real reference-implementation source, networkproto1.c case 0x10):
        // C1,C2 = rev_power (AIN2, the real reflected-power reading,
        // what this function returns), C3,C4 = user_adc0 (AIN3, "MKII PA
        // Volts" - a completely different measurement, NOT reflected
        // power). The original implementation read C3,C4 here on the
        // wrong assumption this register had the same 32-bit-field shape
        // as forward power's own C0=0x08 register - it doesn't.
        auto c1 = chunk[4];
        auto c2 = chunk[5];
        return (c1 << 8) | c2;
    }

    static std::optional<bool> TryDecodeChunkAdcOverload(std::span<const uint8_t> chunk) {
        auto c0 = chunk[3];
        auto ack = (c0 >> 7) & 1;
        auto raddr = (c0 >> 3) & 0xF;
        if (ack != 0 || raddr != 0) return std::nullopt;

        auto c1 = chunk[4];
        return (c1 & 0x01) != 0;
    }

    static bool TryDecodeChunkHardwarePtt(std::span<const uint8_t> chunk) {
        return (chunk[3] & 0x01) != 0;
    }

    static std::optional<std::array<uint8_t, 4>> TryDecodeChunkI2CResponse(std::span<const uint8_t> chunk) {
        auto c0 = chunk[3];
        if ((c0 & 0x80) == 0) return std::nullopt;
        return std::array<uint8_t, 4>{chunk[4], chunk[5], chunk[6], chunk[7]};
    }

    /// Each sample group is 6 bytes/receiver (3 I + 3 Q, cycled through
    /// receivers 0..N-1) plus one shared 2-byte mic sample per group - so a
    /// 512-byte chunk with an 8-byte header holds (512-8)/((receivers*6)+2)
    /// sample groups.
    static void DecodeChunkMultiReceiver(
        std::span<const uint8_t> chunk, int receiverCount, std::vector<std::vector<IqSample>>& perReceiver) {
        auto sampleArea = chunk.subspan(SampleAreaStart);
        auto bytesPerGroup = static_cast<size_t>(receiverCount) * 6 + 2;
        auto groups = sampleArea.size() / bytesPerGroup;
        for (size_t g = 0; g < groups; g++) {
            auto groupOffset = g * bytesPerGroup;
            for (int r = 0; r < receiverCount; r++) {
                auto offset = groupOffset + static_cast<size_t>(r) * 6;
                auto iRaw = Read24BitSigned(sampleArea.subspan(offset, 3));
                auto qRaw = Read24BitSigned(sampleArea.subspan(offset + 3, 3));
                perReceiver[static_cast<size_t>(r)].push_back(IqSample{
                    static_cast<float>(iRaw / FullScale24Bit),
                    static_cast<float>(qRaw / FullScale24Bit)});
            }
            // Remaining 2 bytes at groupOffset + receiverCount*6 are the
            // shared mic/sidetone sample - not consumed here (RX-only, for now).
        }
    }
};

} // namespace hl2::protocol
