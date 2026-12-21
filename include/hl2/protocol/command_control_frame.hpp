#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <stdexcept>

// HL2 Metis command/control frame encoding. Each register's own doc comment
// below states its verification status directly - registers explicitly
// marked "independently re-verified" have been checked against the
// official softerhardware/Hermes-Lite2 protocol wiki; any register without
// that marker is inherited/historical and worth checking against the wiki
// before trusting blindly.
namespace hl2::protocol {

/// Sample rate options for register 0x00 bits [25:24].
enum class HermesSampleRate : uint32_t {
    Rate48kHz = 0b00,
    Rate96kHz = 0b01,
    Rate192kHz = 0b10,
    Rate384kHz = 0b11,
};

/// Builds the 5-byte C0-C4 command/control field embedded in every outgoing
/// (PC-to-radio) Metis frame. C0 layout: bit 0 = MOX, bits [7:1] = register
/// address - only one register fits per frame by construction, which
/// naturally satisfies the protocol's keep-alive requirement (any register
/// write, repeated periodically, keeps the connection alive).
class CommandControlFrame {
public:
    static constexpr int FrameLength = 5;
    using Frame = std::array<uint8_t, FrameLength>;

    [[nodiscard]] static constexpr Frame Build(uint8_t registerAddress, uint32_t value, bool mox = false) {
        Frame frame{};
        frame[0] = static_cast<uint8_t>(((registerAddress & 0x7F) << 1) | (mox ? 1 : 0));
        // C1 = MSB .. C4 = LSB, big-endian.
        frame[1] = static_cast<uint8_t>(value >> 24);
        frame[2] = static_cast<uint8_t>(value >> 16);
        frame[3] = static_cast<uint8_t>(value >> 8);
        frame[4] = static_cast<uint8_t>(value);
        return frame;
    }

    /// Register 0x01: TX NCO frequency, in Hz.
    [[nodiscard]] static constexpr Frame SetTxFrequency(uint32_t hz, bool mox = false) {
        return Build(0x01, hz, mox);
    }

    /// Register 0x02: RX1 NCO frequency, in Hz.
    [[nodiscard]] static constexpr Frame SetRx1Frequency(uint32_t hz, bool mox = false) {
        return Build(0x02, hz, mox);
    }

    /// Registers 0x02-0x08 (RX1-RX7 NCO frequency), 1-based receiverIndex.
    /// Capped at 4 (this project's own scope decision, not a protocol limit).
    [[nodiscard]] static Frame SetReceiverFrequency(int receiverIndex, uint32_t hz, bool mox = false) {
        if (receiverIndex < 1 || receiverIndex > 4)
            throw std::out_of_range("receiverIndex must be 1-4 (this project's multi-receiver scope cap)");
        return Build(static_cast<uint8_t>(0x02 + (receiverIndex - 1)), hz, mox);
    }

    /// Register 0x00: receiver count, sample rate, and "openHPSDR Rx Antenna"
    /// combined - bit layout confirmed 2026-08-16 directly against the
    /// official softerhardware/Hermes-Lite2 GitHub wiki's own Protocol
    /// page: [25:24] sample rate, [23:17] open collector outputs (7 bits -
    /// confirmed this project's own existing 0x7F cap was already
    /// correct), [13] Rx Antenna, [12] "FPGA power supply switching clock"
    /// (0=on/1=off - this project's own disablePsSync maps onto this
    /// directly: a known-good reference implementation's "Disable PS Sync"
    /// checked = sync clock off = bit set), [11] "Fan/Band Volts PWM select"
    /// (0=Fan,1=Band Volts), [6:3]
    /// receiver count, [2] Duplex mode, [0] MOX.
    [[nodiscard]] static Frame SetGeneralConfig(
        int receiverCount, HermesSampleRate sampleRate, bool rxAntennaBit = false,
        int openCollectorOutputs = 0, bool bandVolts = false, bool disablePsSync = false,
        bool duplexMode = false, bool mox = false) {
        if (receiverCount < 1 || receiverCount > 12)
            throw std::out_of_range("receiverCount must be 1-12 per the HL2 protocol's 4-bit field");
        if (openCollectorOutputs < 0 || openCollectorOutputs > 0x7F)
            throw std::out_of_range("openCollectorOutputs must be 0-127 (7 bits)");

        uint32_t value = static_cast<uint32_t>((receiverCount - 1) & 0x0F) << 3;
        value |= static_cast<uint32_t>(sampleRate) << 24;
        if (rxAntennaBit) value |= 1u << 13;
        value |= static_cast<uint32_t>(openCollectorOutputs) << 17;
        if (bandVolts) value |= 1u << 11;
        if (disablePsSync) value |= 1u << 12;
        if (duplexMode) value |= 1u << 2;
        return Build(0x00, value, mox);
    }

    /// Register 0x3a: whether the HL2 resets itself when the controlling
    /// software disconnects - built from a known-good reference
    /// implementation's own real behavior.
    [[nodiscard]] static constexpr Frame SetResetOnDisconnect(bool enabled, bool mox = false) {
        return Build(0x3a, enabled ? 1u : 0u, mox);
    }

    /// Register 0x09, bit 19: onboard PA enable.
    [[nodiscard]] static constexpr Frame SetPaEnable(bool enabled, bool mox = false) {
        return Build(0x09, enabled ? (1u << 19) : 0u, mox);
    }

    /// Register 0x09, bit 18: forces the antenna connector to always be
    /// routed to the receiver (only meaningful with the PA off).
    [[nodiscard]] static constexpr Frame SetAntennaAlwaysRx(bool mox = false) {
        return Build(0x09, 1u << 18, mox);
    }

    /// Register 0x09, bits 18+19+[31:28] combined in ONE write -
    /// SetPaEnable/SetAntennaAlwaysRx must NEVER both be called independently
    /// from live code (a periodic keep-alive re-send of one would silently
    /// clear the other's bit, since each Build() call sends a fresh 32-bit
    /// register value with only its own bits set). This specific hazard
    /// claim is inherited, not independently re-verified against the
    /// official protocol wiki - worth confirming if register 0x09 behavior
    /// is ever in question.
    [[nodiscard]] static Frame SetAntennaAndPaState(bool paEnabled, int driveLevel = 0, bool mox = false) {
        if (driveLevel < 0 || driveLevel > 15)
            throw std::out_of_range("driveLevel must be 0-15 (the register's 4-bit TX Drive Level field)");

        uint32_t value = paEnabled ? (1u << 19) : (1u << 18);
        value |= static_cast<uint32_t>(driveLevel) << 28;
        return Build(0x09, value, mox);
    }

    /// Register 0x0a: RX front-end attenuation, 0 (max gain, +19dB) to 31
    /// (min gain, -12dB) - "compatible mode" per the real wiki (bit 6=1,
    /// field LNA[5:0]). Independently re-verified 2026-08-23 directly
    /// against the official protocol page (github.com/softerhardware/
    /// Hermes-Lite2/wiki/Protocol, "0x0a [6] See LNA gain section" /
    /// "0x0a [5:0] LNA[5:0] gain") - bit 6=1 selects the AD9866's full
    /// -12dB..+48dB direct-gain range, and this function's own `31 -
    /// attenuation` formula lands exactly on the wiki's documented +19dB
    /// reference point at value=31, matching the doc-comment's own claimed
    /// 0=+19dB/31=-12dB endpoints exactly - confirmed correct, not
    /// previously independently checked (no longer just trusting an
    /// inherited, unverified claim).
    [[nodiscard]] static Frame SetRxAttenuation(int attenuation, bool mox = false) {
        if (attenuation < 0 || attenuation > 31)
            throw std::out_of_range("attenuation must be 0-31 (the register's 5-bit field)");

        uint32_t value = static_cast<uint32_t>(31 - attenuation) | (1u << 6);
        return Build(0x0a, value, mox);
    }

    /// Register 0x0a bit 22 = PureSignal enable (official HL2 protocol wiki: "0x0a [22] PureSignal (0=disable, 1=enable)"); the same register
    /// holds the LNA bits [6] and [5:0], so those are kept exactly as they are in `existing`. Returns `existing` with only bit 22 changed.
    [[nodiscard]] static constexpr Frame WithPureSignal(Frame existing, bool on) {
        // Bit 22 lives in C2 (value bits 23:16) as bit 6.
        if (on) existing[2] = static_cast<uint8_t>(existing[2] | 0x40);
        else existing[2] = static_cast<uint8_t>(existing[2] & ~0x40);
        return existing;
    }

    /// Register 0x0a while TRANSMITTING with PureSignal: the same frame, but the LNA gain field (C4: bit 6 = full-range enable, bits 5:0 = gain 0-60)
    /// carries the transmit-time gain. This is what a working HL2 PureSignal host (Thetis/Lyra) puts on the wire during MOX; the receive gain is
    /// restored by sending the unmodified frame at key-up. The PureSignal bit and every other bit are left as they are in `existing`.
    [[nodiscard]] static constexpr Frame WithTxGain(Frame existing, int gainValue) {
        if (gainValue < 0) gainValue = 0;
        if (gainValue > 60) gainValue = 60;
        existing[4] = static_cast<uint8_t>((existing[4] & 0x80u) | 0x40u | (static_cast<unsigned>(gainValue) & 0x3Fu));
        return existing;
    }

    /// Register 0x0e: hardware-managed LNA gain during transmit (official HL2 protocol wiki: "0x0e [15] enable hardware managed LNA gain for TX",
    /// "0x0e [13:8] LNA[5:0] gain during TX"). `gainValue` is the same 0-60 AD9866 direct-gain scale as SetRxGainFullRange. Used by PureSignal to
    /// set the feedback level without touching the receive gain. Only these two fields are written.
    [[nodiscard]] static Frame SetTxLnaGain(bool enable, int gainValue, bool mox = false) {
        if (gainValue < 0 || gainValue > 60)
            throw std::out_of_range("gainValue must be 0-60 (the AD9866 direct-control range)");
        uint32_t value = (static_cast<uint32_t>(gainValue) & 0x3Fu) << 8;
        if (enable) value |= (1u << 15);
        return Build(0x0e, value, mox);
    }

    /// Register 0x0a, full-range mode (bit 6 = 1): gainValue (0-60) direct to
    /// the AD9866, -12dB (0) to +48dB (60). Independently re-verified
    /// 2026-08-23 against the official protocol wiki (see SetRxAttenuation's
    /// own remarks just above for the exact quoted text and full math
    /// check) - the -28..31 dB UI range this is driven from (Step/Auto
    /// Attenuate) maps onto this field via the same `31 - value` formula,
    /// landing on -12dB (value=0, max attenuation) through +47dB
    /// (value=59, max boost), both consistent with the wiki's documented
    /// endpoints.
    [[nodiscard]] static Frame SetRxGainFullRange(int gainValue, bool mox = false) {
        if (gainValue < 0 || gainValue > 60)
            throw std::out_of_range("gainValue must be 0-60 (the AD9866 direct-control range)");

        uint32_t value = static_cast<uint32_t>(gainValue) | (1u << 6);
        return Build(0x0a, value, mox);
    }

    /// Register 0x17: TX buffer latency (ms) and PTT hang (ms) - HL2-specific
    /// gateware register, defaults match a known-good reference
    /// implementation's own HL2 defaults (20/12).
    [[nodiscard]] static Frame SetTxLatencyAndPttHang(int txLatencyMs, int pttHangMs, bool mox = false) {
        if (txLatencyMs < 0 || txLatencyMs > 70)
            throw std::out_of_range("txLatencyMs must be 0-70 (matches the reference implementation's own HL2 UI bound)");
        if (pttHangMs < 0 || pttHangMs > 30)
            throw std::out_of_range("pttHangMs must be 0-30 (matches the reference implementation's own HL2 UI bound)");

        uint32_t value = (static_cast<uint32_t>(pttHangMs) << 8) | static_cast<uint32_t>(txLatencyMs);
        return Build(0x17, value, mox);
    }

    // ---- CW transmit (2026-10-20) ----------------------------------------------------------------------------------------
    // The radio generates the Morse itself (keying, sidetone, hang time); these three registers set that up and the PC then only
    // flags key-down in the transmit samples (TxIqFrame, bit 0 of the low byte). Layout follows the OpenHPSDR protocol 1 CW
    // registers as the Hermes Lite 2 gateware uses them; see CREDITS.md. Only enable CW for the length of a send: it is a
    // radio-side mode, not a setting to leave on for SSB.

    /// Register 0x0F (C0 0x1E): CW on/off (C1), sidetone volume (C2, 0-127), RF delay before the carrier rises (C3, ms).
    [[nodiscard]] static Frame SetCwEnable(bool enabled, int sidetoneLevel, int rfDelayMs, bool mox = false) {
        if (sidetoneLevel < 0 || sidetoneLevel > 127) throw std::out_of_range("sidetoneLevel must be 0-127");
        if (rfDelayMs < 0 || rfDelayMs > 255) throw std::out_of_range("rfDelayMs must be 0-255");
        const uint32_t value = ((enabled ? 1u : 0u) << 24) | (static_cast<uint32_t>(sidetoneLevel) << 16) | (static_cast<uint32_t>(rfDelayMs) << 8);
        return Build(0x0F, value, mox);
    }

    /// Register 0x10 (C0 0x20): hang time after the last element (10 bits, ms, split over C1 and the low 2 bits of C2) and sidetone
    /// frequency (12 bits, Hz, split over C3 and the low 4 bits of C4).
    [[nodiscard]] static Frame SetCwHangAndSidetone(int hangMs, int sidetoneHz, bool mox = false) {
        if (hangMs < 0 || hangMs > 1023) throw std::out_of_range("hangMs must be 0-1023");
        if (sidetoneHz < 0 || sidetoneHz > 4095) throw std::out_of_range("sidetoneHz must be 0-4095");
        const uint32_t value = (static_cast<uint32_t>(hangMs >> 2) << 24) | (static_cast<uint32_t>(hangMs & 3) << 16) |
                               (static_cast<uint32_t>(sidetoneHz >> 4) << 8) | static_cast<uint32_t>(sidetoneHz & 0xF);
        return Build(0x10, value, mox);
    }

    /// Register 0x0B (C0 0x16): reverse paddles (C2 bit 6), keyer speed in WPM (C3 bits 5-0), keyer type (C3 bits 7-6: 0 = off,
    /// 1 = iambic A, 2 = iambic B) and weight (C4 bits 6-0), strict character spacing (C4 bit 7).
    [[nodiscard]] static Frame SetCwKeyer(int speedWpm, int weight, bool reversePaddles, int keyerType, bool strictSpacing, bool mox = false) {
        if (speedWpm < 1 || speedWpm > 63) throw std::out_of_range("speedWpm must be 1-63");
        if (weight < 0 || weight > 100) throw std::out_of_range("weight must be 0-100");
        if (keyerType < 0 || keyerType > 2) throw std::out_of_range("keyerType must be 0-2");
        const uint32_t value = ((reversePaddles ? 1u : 0u) << 22) | ((static_cast<uint32_t>(keyerType) << 6 | static_cast<uint32_t>(speedWpm)) << 8) |
                               ((strictSpacing ? 1u : 0u) << 7) | static_cast<uint32_t>(weight);
        return Build(0x0B, value, mox);
    }

    // ---- Standard HPSDR Protocol 1 radios (Apache Labs ANAN, 2026-10-23) -------------------------------------------------
    // The Hermes Lite 2 speaks Protocol 1 with its own extensions (extra bits in register 0x00, a different attenuator register
    // layout, and registers 0x0B-0x10, 0x17, 0x3a-0x3d that mean something else or nothing on an ANAN). When the radio is a standard
    // Protocol 1 ANAN driven receive only, every frame is passed through this filter first: only the receiver count, sample rate, the
    // open-collector bits and the receiver frequencies survive; everything else (PA, drive, transmit frequency, CW, I2C...) is dropped.
    // Register 0x00 keeps value bits 25:24 (sample rate), 23:17 (open collector) and 6:3 -> 5:3 (receiver count - 1); the HL2's
    // C3 bits (band volts, power-supply sync, Rx antenna) and duplex are cleared so they cannot set ADC dither/random or Alex relays.
    [[nodiscard]] static std::optional<Frame> AdaptForStandardProtocol1(const Frame& in) {
        const uint8_t reg = static_cast<uint8_t>(in[0] >> 1);
        if (reg >= 0x02 && reg <= 0x08) {
            Frame out = in;
            out[0] = static_cast<uint8_t>(reg << 1);   // receive only: the MOX bit is never set
            return out;
        }
        if (reg == 0x00) {
            const uint32_t value = (static_cast<uint32_t>(in[1]) << 24) | (static_cast<uint32_t>(in[2]) << 16) |
                                   (static_cast<uint32_t>(in[3]) << 8) | in[4];
            const uint32_t keep = (3u << 24) | (0x7Fu << 17) | (7u << 3);
            return Build(0x00, value & keep, false);
        }
        return std::nullopt;
    }

    /// Standard Protocol 1 step attenuator (address 0x0A / C0 0x14): C4 bits 4:0 = attenuation in dB (0-31), bit 5 = enable.
    [[nodiscard]] static Frame SetStandardStepAttenuator(int db) {
        if (db < 0 || db > 31) throw std::out_of_range("db must be 0-31");
        return Build(0x0A, static_cast<uint32_t>(db) | (1u << 5), false);
    }

    /// Registers 0x3c (I2C bus 1) / 0x3d (I2C bus 2) - real HL2 IO Board
    /// I2C transaction request, confirmed 2026-08-16 directly against the
    /// official softerhardware/Hermes-Lite2 GitHub wiki's own Protocol
    /// page: [31:24] cookie (0x06=write, 0x07=read), [23] stop condition,
    /// [22:16] 7-bit target device address, [15:8] control/register byte,
    /// [7:0] data payload byte. Real known device addresses (Hermes-Lite2
    /// wiki's own I2C Control documentation): bus 1/0xd4 = programmable
    /// clock generator, bus 2/0x20 = N2ADR filter selection switch, bus
    /// 2/0x1d = generic IO Board, bus 2/0x2c = digital POT. The read/write
    /// RESULT (for a read request) arrives asynchronously through the
    /// normal status-frame channel, decoded by IqPacketParser::
    /// TryDecodeI2CResponse - NOT a synchronous return value here (this
    /// project's own real UDP/async transport, matching every other
    /// register write in this class).
    [[nodiscard]] static Frame SetI2C(
        int bus, bool isRead, bool stopCondition, int deviceAddress, int controlByte, int dataByte,
        bool mox = false) {
        if (bus != 1 && bus != 2) throw std::out_of_range("bus must be 1 or 2");
        if (deviceAddress < 0 || deviceAddress > 0x7F)
            throw std::out_of_range("deviceAddress must be 0-127 (7-bit I2C address)");
        if (controlByte < 0 || controlByte > 0xFF) throw std::out_of_range("controlByte must be 0-255");
        if (dataByte < 0 || dataByte > 0xFF) throw std::out_of_range("dataByte must be 0-255");

        uint32_t value = (isRead ? 0x07u : 0x06u) << 24;
        if (stopCondition) value |= 1u << 23;
        value |= static_cast<uint32_t>(deviceAddress) << 16;
        value |= static_cast<uint32_t>(controlByte) << 8;
        value |= static_cast<uint32_t>(dataByte);

        uint8_t registerAddress = (bus == 1) ? 0x3c : 0x3d;
        return Build(registerAddress, value, mox);
    }
};

} // namespace hl2::protocol
