#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

#include "hl2/protocol2/p2_alex.hpp"
#include "hl2/protocol2/p2_packets.hpp"

// Protocol 2 transmit choices (2026-12-03). TESTING: written from the protocol specification and from facts read in other GPL programs
// (piHPSDR for the Alex bits; Lyra-SDR-cpp for the Brick 2 and the key order), as this program's own code. NOT run on a real radio.
// Pure functions only; the session decides when anything is sent.
namespace hl2::protocol2 {

/// Which radio the operator says is connected. The Brick 2 reports the same board number as an early ANAN but has no Alex board, so the
/// discovery reply cannot tell them apart.
enum class RadioProfile { Anan, Brick2 };

inline constexpr double kTxMinHz = 1'500'000.0;
inline constexpr double kTxMaxHz = 54'000'000.0;
inline constexpr uint8_t kTxRxAttenuationDb = 31;   // the receive converters are fully attenuated while transmitting

/// True when this program knows how to put the radio on the air: an ANAN with a known filter board, or the Brick 2; the clock must be
/// 122.88 MHz (a 125 MHz TRX Duo stays receive only).
[[nodiscard]] constexpr bool CanTransmit(RadioProfile profile, uint8_t boardType, double dspClockHz) {
    if (dspClockHz != kDefaultDspClockHz) return false;
    return profile == RadioProfile::Brick2 || HasEarlierAlex(boardType) || HasBandPassFilters(boardType);
}

[[nodiscard]] constexpr bool TransmitFrequencyAllowed(double hz) { return hz >= kTxMinHz && hz <= kTxMaxHz; }

/// ANAN: the receive words with the transmit relay, the transmit low-pass and the antenna put into the upper half; the second word
/// carries the same upper half (specification: "Alex1 upper 16 bits carry the Alex0 TX relay word").
[[nodiscard]] constexpr AlexWords AnanTransmitAlexWords(const AlexWords& receive, double txHz, int antenna) {
    const uint32_t socket = antenna == 3 ? kAlexAntenna3 : antenna == 2 ? kAlexAntenna2 : kAlexAntenna1;
    AlexWords w;
    w.alex0 = (receive.alex0 & 0x0000FFFFu) | AlexLowPass(txHz) | socket | kAlexTransmitRelay;
    w.alex1 = (receive.alex1 & 0x0000FFFFu) | (w.alex0 & 0xFFFF0000u);
    return w;
}

/// Brick 2: one fixed set while transmitting (its filters choose themselves), plus user output byte 1402.
inline constexpr AlexWords kBrick2TransmitAlexWords{0x08040000u, 0x08040100u};
inline constexpr uint8_t kBrick2TransmitUserOutputs = 0x04;

/// The app's drive step (0-15, the Hermes Lite 2 register) as a Protocol 2 drive byte, never above the testing limit (percent of 255).
[[nodiscard]] inline uint8_t DriveByte(int appDriveStep, int limitPercent) {
    const double step = std::clamp(appDriveStep, 0, 15) / 15.0;
    const double limit = std::clamp(limitPercent, 0, 100) / 100.0;
    return static_cast<uint8_t>(std::floor(step * limit * 255.0));
}

/// The I and Q of the app's transmit records (8 bytes each: two unused audio words, then I and Q, 16-bit big-endian) as floats.
inline void AppendTxRecords(std::span<const uint8_t> records, std::vector<IqSampleF>& out) {
    const auto word = [&](size_t at) { return static_cast<float>(static_cast<int16_t>(detail::GetU16(records, at))) / 32767.0f; };
    for (size_t at = 0; at + 8 <= records.size(); at += 8) out.push_back({word(at + 4), word(at + 6)});
}

}  // namespace hl2::protocol2
