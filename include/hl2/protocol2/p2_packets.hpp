#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// openHPSDR "Protocol 2" packet encoders/decoders (2026-10-22), written from the official
// "openHPSDR Ethernet Protocol v4.4" specification (TAPR/OpenHPSDR-Firmware, Protocol 2/Documentation);
// byte offsets are noted per function. This is the wire layer for the Apache Labs ANAN family that speaks
// Protocol 2 (Orion MkII / ANAN-7000DLE, 8000DLE, Saturn / G2, G2-1K, G2E and the Protocol 2 firmware of
// the older boards). Pure functions on byte buffers: no sockets, no state, and nothing here is used by the
// Hermes Lite 2 path (standing rule: the HL2 code must not get any added risk). NOT yet run against a real
// radio. Everything is network byte order (big-endian) except where the spec offers the optional
// little-endian / float DDC formats, which are not implemented (the first General packet selects the
// default big-endian, 3-byte format).
namespace hl2::protocol2 {

inline constexpr uint16_t kDiscoveryPort = 1024;
inline constexpr uint16_t kDefaultDdcSpecificPort = 1025;     // PC -> radio
inline constexpr uint16_t kDefaultDucSpecificPort = 1026;     // PC -> radio
inline constexpr uint16_t kDefaultHighPriorityToRadioPort = 1027;
inline constexpr uint16_t kDefaultHighPriorityFromRadioPort = 1025;
inline constexpr uint16_t kDefaultDdcAudioPort = 1028;        // PC -> radio, speaker audio
inline constexpr uint16_t kDefaultDucIqPort = 1029;           // PC -> radio, TX I/Q
inline constexpr uint16_t kDefaultMicPort = 1026;             // radio -> PC
inline constexpr uint16_t kDefaultWidebandPort = 1027;        // radio -> PC (base, +1 per ADC)
inline constexpr uint16_t kDefaultDdcIqBasePort = 1035;       // radio -> PC, DDC n = base + n

inline constexpr size_t kMaxDdcs = 80;
inline constexpr size_t kSmallPacketSize = 60;                // discovery, general, DUC specific, status
inline constexpr size_t kLargePacketSize = 1444;              // DDC specific, high priority, DUC I/Q
inline constexpr size_t kAudioSamplesPerPacket = 64;
inline constexpr size_t kDucIqSamplesPerPacket = 240;
inline constexpr double kDefaultDspClockHz = 122'880'000.0;

/// Discovery reply byte 11 (spec v4.4 "Board Type"); 11 and 20 are not in the v4.4 text but are used by
/// piHPSDR / Thetis for the G2-1K and G2E, as in hl2::protocol::RadioBoardId.
enum class BoardType : uint8_t {
    Atlas = 0, Hermes = 1, HermesII = 2, Angelia = 3, Orion = 4, OrionMkII = 5, HermesLite = 6,
    Saturn = 10, SaturnMkII = 11, G2E = 20, XmlDescription = 254, FullDescription = 255,
};

namespace detail {
inline void PutU16(std::span<uint8_t> b, size_t at, uint16_t v) { b[at] = static_cast<uint8_t>(v >> 8); b[at + 1] = static_cast<uint8_t>(v); }
inline void PutU32(std::span<uint8_t> b, size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + i] = static_cast<uint8_t>(v >> (24 - 8 * i));
}
inline uint16_t GetU16(std::span<const uint8_t> b, size_t at) { return static_cast<uint16_t>((b[at] << 8) | b[at + 1]); }
inline uint32_t GetU32(std::span<const uint8_t> b, size_t at) {
    return (static_cast<uint32_t>(b[at]) << 24) | (static_cast<uint32_t>(b[at + 1]) << 16) | (static_cast<uint32_t>(b[at + 2]) << 8) | b[at + 3];
}
inline int32_t GetS24(std::span<const uint8_t> b, size_t at) {
    int32_t v = (static_cast<int32_t>(b[at]) << 16) | (static_cast<int32_t>(b[at + 1]) << 8) | b[at + 2];
    return (v & 0x800000) ? (v | ~0xFFFFFF) : v;
}
inline void PutS24(std::span<uint8_t> b, size_t at, int32_t v) {
    b[at] = static_cast<uint8_t>(v >> 16); b[at + 1] = static_cast<uint8_t>(v >> 8); b[at + 2] = static_cast<uint8_t>(v);
}
}  // namespace detail

/// phase_word = 2^32 * frequency / DSP clock (spec: General packet byte 37 / Discovery reply byte 21).
[[nodiscard]] inline uint32_t PhaseWordFromHz(double frequencyHz, double dspClockHz = kDefaultDspClockHz) {
    const double w = std::round(4294967296.0 * frequencyHz / dspClockHz);
    return static_cast<uint32_t>(std::clamp(w, 0.0, 4294967295.0));
}
[[nodiscard]] inline double HzFromPhaseWord(uint32_t phaseWord, double dspClockHz = kDefaultDspClockHz) {
    return static_cast<double>(phaseWord) * dspClockHz / 4294967296.0;
}

/// Exciter / forward / reverse power: W = (adc / 4095 * constant1)^2 / constant2 (spec Appendix A). Example
/// constants: Hermes 3.3 and 0.09 (ANAN-10) / 0.095 (ANAN-100); Orion 5.0 and 0.108.
[[nodiscard]] inline double PowerWattsFromAdc(uint16_t adc, double constant1, double constant2) {
    const double volts = static_cast<double>(adc) / 4095.0 * constant1;
    return volts * volts / constant2;
}

// ---------------------------------------------------------------- discovery
/// 60 bytes to port 1024: sequence 0, byte 4 = 0x02, rest zero.
[[nodiscard]] inline std::array<uint8_t, kSmallPacketSize> BuildDiscoveryRequest() {
    std::array<uint8_t, kSmallPacketSize> p{};
    p[4] = 0x02;
    return p;
}

struct DiscoveryReply {
    bool inUse = false;                 // byte 4: 2 = available, 3 = already connected to another host
    std::array<uint8_t, 6> mac{};       // bytes 5-10
    uint8_t boardType = 0;              // byte 11 (see BoardType)
    uint8_t protocolVersion = 0;        // byte 12 (decimal x10, 104 = 10.4)
    uint8_t firmwareVersion = 0;        // byte 13
    uint8_t numDdcs = 0;                // byte 20
    bool usesPhaseWord = true;          // byte 21: 1 = phase word, 0 = Hz
    uint8_t endianModes = 0;            // byte 22: 0 = big-endian 3-byte only
    uint8_t betaVersion = 0;            // byte 23
};

/// Accepts a reply of at most 128 bytes (longer ones are streaming data), sequence 0, status 2 or 3.
[[nodiscard]] inline std::optional<DiscoveryReply> ParseDiscoveryReply(std::span<const uint8_t> b) {
    if (b.size() < 24 || b.size() > 128) return std::nullopt;
    if (b[0] != 0 || b[1] != 0 || b[2] != 0 || b[3] != 0) return std::nullopt;
    if (b[4] != 2 && b[4] != 3) return std::nullopt;
    DiscoveryReply r;
    r.inUse = b[4] == 3;
    std::copy_n(b.begin() + 5, 6, r.mac.begin());
    r.boardType = b[11];
    r.protocolVersion = b[12];
    r.firmwareVersion = b[13];
    r.numDdcs = b[20];
    r.usesPhaseWord = b[21] != 0;
    r.endianModes = b[22];
    r.betaVersion = b[23];
    return r;
}

// ------------------------------------------------------------------ general
struct GeneralPacket {
    uint32_t sequence = 0;
    /// Port overrides; 0 keeps the spec default (bytes 5-22, 29-32).
    uint16_t ddcSpecificPort = 0, ducSpecificPort = 0, highPriorityToRadioPort = 0, highPriorityFromRadioPort = 0;
    uint16_t ddcAudioPort = 0, ducIqPort = 0, ddc0Port = 0, micPort = 0, wideband0Port = 0;
    uint8_t widebandEnableMask = 0;
    bool phaseWords = true;             // byte 37 bit 3: frequencies sent as phase words (all current FPGA code needs this)
    bool hardwareTimer = true;          // byte 38 bit 0: the radio drops to standby if the host goes quiet
    bool paEnable = false;              // byte 58 bit 0
    uint8_t alexEnableMask = 0;         // byte 59: bit n enables Alex n
};

[[nodiscard]] inline std::array<uint8_t, kSmallPacketSize> BuildGeneralPacket(const GeneralPacket& g) {
    std::array<uint8_t, kSmallPacketSize> p{};
    detail::PutU32(p, 0, g.sequence);
    p[4] = 0x00;
    detail::PutU16(p, 5, g.ddcSpecificPort);
    detail::PutU16(p, 7, g.ducSpecificPort);
    detail::PutU16(p, 9, g.highPriorityToRadioPort);
    detail::PutU16(p, 11, g.highPriorityFromRadioPort);
    detail::PutU16(p, 13, g.ddcAudioPort);
    detail::PutU16(p, 15, g.ducIqPort);
    detail::PutU16(p, 17, g.ddc0Port);
    detail::PutU16(p, 19, g.micPort);
    detail::PutU16(p, 21, g.wideband0Port);
    p[23] = g.widebandEnableMask;
    p[37] = g.phaseWords ? 0x08 : 0x00;
    p[38] = g.hardwareTimer ? 0x01 : 0x00;
    p[39] = 0x00;                       // big-endian, 3-byte DDC I/Q
    p[58] = g.paEnable ? 0x01 : 0x00;
    p[59] = g.alexEnableMask;
    return p;
}

// ------------------------------------------------------------- DDC specific
struct DdcConfig {
    bool enabled = false;
    uint8_t adc = 0;                    // ADC the DDC listens to (the ADC count selects the DAC feedback for PureSignal)
    uint16_t sampleRateKsps = 48;       // 48/96/192/384/768/1536
    uint8_t sampleBits = 24;
    uint8_t syncMask = 0;               // bit n: DDC n is synchronised to this DDC (spec bytes 1363+)
};

struct DdcSpecificPacket {
    uint32_t sequence = 0;
    uint8_t adcCount = 1;
    uint8_t ditherMask = 0, randomMask = 0;
    std::array<DdcConfig, kMaxDdcs> ddc{};
};

[[nodiscard]] inline std::array<uint8_t, kLargePacketSize> BuildDdcSpecificPacket(const DdcSpecificPacket& d) {
    std::array<uint8_t, kLargePacketSize> p{};
    detail::PutU32(p, 0, d.sequence);
    p[4] = d.adcCount;
    p[5] = d.ditherMask;
    p[6] = d.randomMask;
    for (size_t n = 0; n < kMaxDdcs; ++n) {
        const DdcConfig& c = d.ddc[n];
        if (c.enabled) p[7 + n / 8] |= static_cast<uint8_t>(1u << (n % 8));
        const size_t at = 17 + 6 * n;   // ADC, rate[15:8], rate[7:0], CIC1, CIC2, sample size
        p[at] = c.adc;
        detail::PutU16(p, at + 1, c.sampleRateKsps);
        p[at + 5] = c.sampleBits;
        p[1363 + n] = c.syncMask;
    }
    return p;
}

// ------------------------------------------------------------- DUC specific
struct DucSpecificPacket {
    uint32_t sequence = 0;
    uint8_t dacCount = 1;
    // byte 5 CW options
    bool cwEnabled = false, reverseKeys = false, iambic = false, sidetone = false, modeB = false, strictSpacing = false, breakIn = false, eer = false;
    uint8_t sidetoneLevel = 0;          // 0-127
    uint16_t sidetoneHz = 600;
    uint8_t keyerWpm = 20;              // 0-60
    uint8_t keyerWeight = 50;           // 33-66
    uint16_t hangMs = 0;
    uint8_t rfDelayMs = 0;
    uint8_t cwRampMs = 0;               // 0 = let the radio decide, 5-10 otherwise
    bool lineIn = false, micBoost = false;
    bool micPttDisabled = false, micPttOnTip = false, micBias = false, xlrMic = false;   // Orion / Saturn mic options (byte 50)
    uint8_t lineInGain = 0;             // 0 = +12 dB ... 31 = -34.5 dB in 1.5 dB steps
    std::array<uint8_t, 3> txStepAttenuatorDb{};   // RX attenuators held during TX: [0] ADC0, [1] ADC1, [2] ADC2 (bytes 59, 58, 57)
};

[[nodiscard]] inline std::array<uint8_t, kSmallPacketSize> BuildDucSpecificPacket(const DucSpecificPacket& d) {
    std::array<uint8_t, kSmallPacketSize> p{};
    detail::PutU32(p, 0, d.sequence);
    p[4] = d.dacCount;
    p[5] = static_cast<uint8_t>((d.eer ? 0x01 : 0) | (d.cwEnabled ? 0x02 : 0) | (d.reverseKeys ? 0x04 : 0) | (d.iambic ? 0x08 : 0) |
                                (d.sidetone ? 0x10 : 0) | (d.modeB ? 0x20 : 0) | (d.strictSpacing ? 0x40 : 0) | (d.breakIn ? 0x80 : 0));
    p[6] = std::min<uint8_t>(d.sidetoneLevel, 127);
    detail::PutU16(p, 7, d.sidetoneHz);
    p[9] = std::min<uint8_t>(d.keyerWpm, 60);
    p[10] = std::clamp<uint8_t>(d.keyerWeight, 33, 66);
    detail::PutU16(p, 11, d.hangMs);
    p[13] = d.rfDelayMs;
    detail::PutU16(p, 14, 192);          // DUC0 sampling rate, fixed at 192 ksps on current hardware
    p[16] = 24;                          // bits per I/Q sample, fixed
    p[17] = d.cwRampMs;
    p[50] = static_cast<uint8_t>((d.lineIn ? 0x01 : 0) | (d.micBoost ? 0x02 : 0) | (d.micPttDisabled ? 0x04 : 0) | (d.micPttOnTip ? 0x08 : 0) |
                                 (d.micBias ? 0x10 : 0) | (d.xlrMic ? 0x20 : 0));
    p[51] = std::min<uint8_t>(d.lineInGain, 31);
    p[59] = std::min<uint8_t>(d.txStepAttenuatorDb[0], 31);
    p[58] = std::min<uint8_t>(d.txStepAttenuatorDb[1], 31);
    p[57] = std::min<uint8_t>(d.txStepAttenuatorDb[2], 31);
    return p;
}

// ------------------------------------------------------------ high priority
struct HighPriorityPacket {
    uint32_t sequence = 0;
    bool run = false;
    std::array<bool, 4> ptt{};          // byte 4 bits 1-4
    bool cwxEnable = false, cwxDot = false, cwxDash = false;   // byte 5
    std::array<uint32_t, kMaxDdcs> ddcPhaseWord{};   // bytes 9 + 4n
    uint32_t ducPhaseWord = 0;          // bytes 329-332
    uint8_t drive = 0;                  // byte 345, 0-255
    uint16_t clientControl = 0;         // bytes 1396-1397 (v4.4): bit 0 = TUNE in progress
    uint16_t catTcpPort = 0;            // bytes 1398-1399
    uint8_t transverterAndAudio = 0;    // byte 1400 (8000DLE): bit 0 XVTR enable, bit 1 audio mute
    uint8_t openCollector = 0;          // byte 1401: bits 1-7 = OC1-OC7
    uint8_t userOutputs = 0;            // byte 1402
    uint32_t alex0 = 0;                 // bytes 1432-1435
    uint32_t alex1 = 0;                 // bytes 1428-1431 (upper 16 bits carry the Alex0 TX relay word)
    uint8_t stepAttenuatorAdc0Db = 0;   // byte 1443
    uint8_t stepAttenuatorAdc1Db = 0;   // byte 1442
};

[[nodiscard]] inline std::array<uint8_t, kLargePacketSize> BuildHighPriorityPacket(const HighPriorityPacket& h) {
    std::array<uint8_t, kLargePacketSize> p{};
    detail::PutU32(p, 0, h.sequence);
    p[4] = static_cast<uint8_t>((h.run ? 0x01 : 0) | (h.ptt[0] ? 0x02 : 0) | (h.ptt[1] ? 0x04 : 0) | (h.ptt[2] ? 0x08 : 0) | (h.ptt[3] ? 0x10 : 0));
    p[5] = static_cast<uint8_t>((h.cwxEnable ? 0x01 : 0) | (h.cwxDot ? 0x02 : 0) | (h.cwxDash ? 0x04 : 0));
    for (size_t n = 0; n < kMaxDdcs; ++n) detail::PutU32(p, 9 + 4 * n, h.ddcPhaseWord[n]);
    detail::PutU32(p, 329, h.ducPhaseWord);
    p[345] = h.drive;
    detail::PutU16(p, 1396, h.clientControl);
    detail::PutU16(p, 1398, h.catTcpPort);
    p[1400] = h.transverterAndAudio;
    p[1401] = h.openCollector;
    p[1402] = h.userOutputs;
    detail::PutU32(p, 1428, h.alex1);
    detail::PutU32(p, 1432, h.alex0);
    p[1442] = std::min<uint8_t>(h.stepAttenuatorAdc1Db, 31);
    p[1443] = std::min<uint8_t>(h.stepAttenuatorAdc0Db, 31);
    return p;
}

struct HighPriorityStatus {
    uint32_t sequence = 0;
    bool ptt = false, dot = false, dash = false, pllLocked = false;
    uint8_t adcOverloadMask = 0;                   // byte 5, bit n = ADCn overloaded
    uint16_t exciterPowerRaw = 0;                  // bytes 6-7
    uint16_t forwardPowerRaw = 0;                  // bytes 14-15
    uint16_t reversePowerRaw = 0;                  // bytes 22-23
    uint8_t fifoFlags = 0;                         // byte 30 (G2): bit0 DDC overflow, 1 mic overflow, 2 DUC underflow, 3 speaker underflow
    uint16_t ddcFifoDepth = 0, micFifoDepth = 0, ducFifoDepth = 0, speakerFifoDepth = 0;   // bytes 31-38
    uint16_t adc0MaxMagnitude = 0, adc1MaxMagnitude = 0;                                   // bytes 39-42 (v4.4)
    uint16_t supplyRaw = 0;                        // bytes 49-50
    std::array<uint16_t, 4> userAdcRaw{};          // bytes 51-58: [0] = ADC0 at 57-58 ... [3] = ADC3 at 51-52
    uint8_t userInputs = 0;                        // byte 59
};

[[nodiscard]] inline std::optional<HighPriorityStatus> ParseHighPriorityStatus(std::span<const uint8_t> b) {
    if (b.size() < kSmallPacketSize) return std::nullopt;
    HighPriorityStatus s;
    s.sequence = detail::GetU32(b, 0);
    s.ptt = (b[4] & 0x01) != 0;
    s.dot = (b[4] & 0x02) != 0;
    s.dash = (b[4] & 0x04) != 0;
    s.pllLocked = (b[4] & 0x10) != 0;
    s.adcOverloadMask = b[5];
    s.exciterPowerRaw = detail::GetU16(b, 6);
    s.forwardPowerRaw = detail::GetU16(b, 14);
    s.reversePowerRaw = detail::GetU16(b, 22);
    s.fifoFlags = b[30] & 0x0F;
    s.ddcFifoDepth = detail::GetU16(b, 31);
    s.micFifoDepth = detail::GetU16(b, 33);
    s.ducFifoDepth = detail::GetU16(b, 35);
    s.speakerFifoDepth = detail::GetU16(b, 37);
    s.adc0MaxMagnitude = detail::GetU16(b, 39);
    s.adc1MaxMagnitude = detail::GetU16(b, 41);
    s.supplyRaw = detail::GetU16(b, 49);
    for (size_t i = 0; i < 4; ++i) s.userAdcRaw[i] = detail::GetU16(b, 57 - 2 * i);
    s.userInputs = b[59];
    return s;
}

// --------------------------------------------------------------- data planes
struct IqSampleF {
    float i, q;
};

struct DdcPacket {
    uint32_t sequence = 0;
    uint64_t timestamp = 0;
    uint16_t bitsPerSample = 0;
    std::vector<IqSampleF> samples;     // normalised to [-1, 1)
};

/// DDC I/Q packet (radio -> PC, port 1035 + n): seq, 64-bit timestamp (4-11), bits per sample (12-13), samples per
/// frame (14-15), then 3-byte signed I and Q pairs from byte 16. Only the 24-bit format is decoded.
[[nodiscard]] inline std::optional<DdcPacket> ParseDdcPacket(std::span<const uint8_t> b) {
    if (b.size() < 16) return std::nullopt;
    DdcPacket d;
    d.sequence = detail::GetU32(b, 0);
    d.timestamp = (static_cast<uint64_t>(detail::GetU32(b, 4)) << 32) | detail::GetU32(b, 8);
    d.bitsPerSample = detail::GetU16(b, 12);
    const size_t count = detail::GetU16(b, 14);
    if (d.bitsPerSample != 24 || b.size() < 16 + count * 6) return std::nullopt;
    d.samples.reserve(count);
    constexpr float kScale = 1.0f / 8388608.0f;
    for (size_t n = 0; n < count; ++n) {
        const size_t at = 16 + 6 * n;
        d.samples.push_back({static_cast<float>(detail::GetS24(b, at)) * kScale, static_cast<float>(detail::GetS24(b, at + 3)) * kScale});
    }
    return d;
}

/// TX I/Q for DUC0 (PC -> radio, port 1029): seq then up to 240 pairs of 3-byte signed samples; unused slots stay zero.
[[nodiscard]] inline std::array<uint8_t, kLargePacketSize> BuildDucIqPacket(uint32_t sequence, std::span<const IqSampleF> samples) {
    std::array<uint8_t, kLargePacketSize> p{};
    detail::PutU32(p, 0, sequence);
    const size_t count = std::min(samples.size(), kDucIqSamplesPerPacket);
    for (size_t n = 0; n < count; ++n) {
        const auto toS24 = [](float v) { return static_cast<int32_t>(std::lround(std::clamp(v, -1.0f, 0.9999999f) * 8388608.0f)); };
        detail::PutS24(p, 4 + 6 * n, toS24(samples[n].i));
        detail::PutS24(p, 7 + 6 * n, toS24(samples[n].q));
    }
    return p;
}

/// Speaker audio (PC -> radio, port 1028): seq then 64 left/right pairs of 16-bit signed samples (260 bytes).
[[nodiscard]] inline std::array<uint8_t, 4 + 4 * kAudioSamplesPerPacket> BuildAudioPacket(uint32_t sequence, std::span<const int16_t> left, std::span<const int16_t> right) {
    std::array<uint8_t, 4 + 4 * kAudioSamplesPerPacket> p{};
    detail::PutU32(p, 0, sequence);
    for (size_t n = 0; n < kAudioSamplesPerPacket; ++n) {
        const int16_t l = n < left.size() ? left[n] : 0, r = n < right.size() ? right[n] : 0;
        detail::PutU16(p, 4 + 4 * n, static_cast<uint16_t>(l));
        detail::PutU16(p, 6 + 4 * n, static_cast<uint16_t>(r));
    }
    return p;
}

/// Microphone packet (radio -> PC, port 1026): seq then 64 signed 16-bit samples at 48 ksps (132 bytes).
[[nodiscard]] inline std::optional<std::vector<int16_t>> ParseMicPacket(std::span<const uint8_t> b) {
    if (b.size() < 4 + 2 * kAudioSamplesPerPacket) return std::nullopt;
    std::vector<int16_t> out(kAudioSamplesPerPacket);
    for (size_t n = 0; n < kAudioSamplesPerPacket; ++n) out[n] = static_cast<int16_t>(detail::GetU16(b, 4 + 2 * n));
    return out;
}

}  // namespace hl2::protocol2
