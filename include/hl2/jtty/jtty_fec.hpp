#pragma once

#include <array>
#include <cstdint>
#include <vector>

// JTTY error-correction layer (2026-10-08). JTTY is the keyboard-to-keyboard mode added to WSJT-X 3.2 by the WSJT
// Development Group (K1JT, G4WJS, K9AN and others; WSJT-X is free software under the GNU GPL v3). This module is OUR OWN C++
// code, but the protocol it implements - the 34-bit frame, the CRC-12, the 13-symbol sync pattern, the tail-biting
// rate-1/2 convolutional code and its Gray-coded 4-tone mapping - was taken from reading WSJT-X 3.2.0-rc1's lib/jtty
// (tbcc.f90, jtty_fec_mod.f90, jtty_tbcc_code_profile.f90), so it is credited in CREDITS.md. Everything here is a
// required protocol constant: any receiver that disagrees on one of them cannot decode the other's frames.
//
// One frame is 59 symbols: the 13 sync symbols, then 46 data symbols. The 46 data symbols carry 34 payload bits plus a
// 12-bit CRC (46 bits) through the rate-1/2 code (92 coded bits, two per 4-FSK symbol).
namespace hl2::jtty {

constexpr int kPayloadBits = 34;
constexpr int kCrcBits = 12;
constexpr int kInfoBits = kPayloadBits + kCrcBits;   // 46
constexpr int kSyncSymbols = 13;
constexpr int kDataSymbols = kInfoBits;              // one 4-FSK symbol per information bit (rate 1/2, 2 bits per symbol)
constexpr int kFrameSymbols = kSyncSymbols + kDataSymbols; // 59
constexpr int kReservedBit = 33;                     // 1-based; always 0 in version 1
constexpr int kEomBit = 34;                          // 1-based; 1 on the last frame of a message

using Payload = std::array<uint8_t, kPayloadBits>;   // bits, index 0 = bit 1 (most significant)

/// The 13-symbol sync pattern (tone numbers 0..3) sent at the start of every frame.
extern const std::array<uint8_t, kSyncSymbols> kSyncPattern;

/// Payload -> the 46 data tones (0..3): CRC-12 appended, then the tail-biting convolutional encode.
[[nodiscard]] std::array<uint8_t, kDataSymbols> EncodePayload(const Payload& payload);

/// Payload -> the whole 59-tone frame (sync, then data).
[[nodiscard]] std::array<uint8_t, kFrameSymbols> EncodeFrame(const Payload& payload);

/// True when the 46 information bits (34 payload + 12 CRC) divide out to a zero remainder.
[[nodiscard]] bool InfoBitsPassCrc(const std::array<uint8_t, kInfoBits>& infoBits);

struct DecodedFrame {
    Payload payload{};
    float metric = 0.0f;   // sum of the detected tone energies along the chosen path (higher is better)
};

/// energies[t][tone]: non-negative energy measured for each of the four tones in each of the 46 data symbols.
/// Runs the circular (tail-biting) Viterbi search for the `listSize` best paths and returns those whose CRC checks out and
/// whose reserved bit is zero, best first. Empty when nothing passes.
[[nodiscard]] std::vector<DecodedFrame> DecodeFrameEnergies(const std::array<std::array<float, 4>, kDataSymbols>& energies,
                                                            int listSize = 4);

} // namespace hl2::jtty
