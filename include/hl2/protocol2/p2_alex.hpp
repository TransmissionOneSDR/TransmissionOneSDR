#pragma once

#include <algorithm>
#include <cstdint>

// The receive side of the Apache Labs ANAN "Alex" filter and antenna relays on Protocol 2 (2026-12-01): which bits of the two 32-bit Alex
// words in the High Priority packet to set for a given receive frequency and antenna. Bit values and band edges are the ones piHPSDR
// (dl1ycf/pihpsdr, GPL-3.0: src/alex.h, src/new_protocol.c) uses while receiving; this is written for this program, not copied.
// NOT yet run against a real radio.
//
// RECEIVE ONLY, on purpose: nothing here can set the transmit/receive relay, the PureSignal relay, or a transmit antenna or filter for
// the transmit side. A transmitter would need its own, separately tested, selection.
namespace hl2::protocol2 {

inline constexpr uint32_t kAlexAntenna1 = 0x01000000;       // while receiving, the ANT bits in Alex 0 say which antenna is listened to
inline constexpr uint32_t kAlexAntenna2 = 0x02000000;
inline constexpr uint32_t kAlexAntenna3 = 0x04000000;
inline constexpr uint32_t kAlexTransmitRelay = 0x08000000;  // never set here; named so the tests can prove it
inline constexpr uint32_t kAlexPureSignalRelay = 0x00040000;// never set here

// High-pass filters of the earlier boards (ANAN-10/100/100D/200D).
inline constexpr uint32_t kAlexHpf13MHz = 0x00000002;
inline constexpr uint32_t kAlexHpf20MHz = 0x00000004;
inline constexpr uint32_t kAlex6mPreamp = 0x00000008;
inline constexpr uint32_t kAlexHpf9_5MHz = 0x00000010;
inline constexpr uint32_t kAlexHpf6_5MHz = 0x00000020;
inline constexpr uint32_t kAlexHpf1_5MHz = 0x00000040;
inline constexpr uint32_t kAlexHpfBypass = 0x00001000;

// Band-pass filters of the later boards (7000DLE, 8000DLE, Orion MkII, G2, G2-1K, G2E): the same bit positions with new meanings.
inline constexpr uint32_t kAlexBpf20_15 = 0x00000002;
inline constexpr uint32_t kAlexBpf12_10 = 0x00000004;
inline constexpr uint32_t kAlexBpf6mPreamp = 0x00000008;
inline constexpr uint32_t kAlexBpf40_30 = 0x00000010;
inline constexpr uint32_t kAlexBpf80_60 = 0x00000020;
inline constexpr uint32_t kAlexBpf160 = 0x00000040;
inline constexpr uint32_t kAlexBpfBypass = 0x00001000;

// Low-pass filters. On the earlier boards the antenna sockets reach the receiver through them, so one must be chosen to receive.
inline constexpr uint32_t kAlexLpf30_20 = 0x00100000;
inline constexpr uint32_t kAlexLpf60_40 = 0x00200000;
inline constexpr uint32_t kAlexLpf80 = 0x00400000;
inline constexpr uint32_t kAlexLpf160 = 0x00800000;
inline constexpr uint32_t kAlexLpf6mBypass = 0x20000000;
inline constexpr uint32_t kAlexLpf12_10 = 0x40000000;
inline constexpr uint32_t kAlexLpf17_15 = 0x80000000;

// Discovery board-type numbers (see BoardType in p2_packets.hpp).
[[nodiscard]] constexpr bool HasEarlierAlex(uint8_t boardType) { return boardType >= 1 && boardType <= 4; }
[[nodiscard]] constexpr bool HasBandPassFilters(uint8_t boardType) { return boardType == 5 || boardType == 10 || boardType == 11 || boardType == 20; }

/// General packet byte 59. The two-converter later boards have a second filter board; the G2E has one. 0 for a board with no Alex.
[[nodiscard]] constexpr uint8_t AlexEnableMask(uint8_t boardType) {
    if (boardType == 5 || boardType == 10 || boardType == 11) return 0x03;
    return (HasEarlierAlex(boardType) || boardType == 20) ? 0x01 : 0x00;
}

[[nodiscard]] constexpr uint32_t AlexHighPass(double hz) {
    if (hz < 1'800'000.0) return kAlexHpfBypass;
    if (hz < 6'500'000.0) return kAlexHpf1_5MHz;
    if (hz < 9'500'000.0) return kAlexHpf6_5MHz;
    if (hz < 13'000'000.0) return kAlexHpf9_5MHz;
    if (hz < 20'000'000.0) return kAlexHpf13MHz;
    if (hz < 50'000'000.0) return kAlexHpf20MHz;
    return kAlex6mPreamp;
}

[[nodiscard]] constexpr uint32_t AlexBandPass(double hz) {
    if (hz < 1'500'000.0) return kAlexBpfBypass;
    if (hz < 2'100'000.0) return kAlexBpf160;
    if (hz < 5'500'000.0) return kAlexBpf80_60;
    if (hz < 11'000'000.0) return kAlexBpf40_30;
    if (hz < 22'000'000.0) return kAlexBpf20_15;
    if (hz < 35'000'000.0) return kAlexBpf12_10;
    return kAlexBpf6mPreamp;
}

[[nodiscard]] constexpr uint32_t AlexLowPass(double hz) {
    if (hz > 35'600'000.0) return kAlexLpf6mBypass;
    if (hz > 24'000'000.0) return kAlexLpf12_10;
    if (hz > 16'500'000.0) return kAlexLpf17_15;
    if (hz > 8'000'000.0) return kAlexLpf30_20;
    if (hz > 5'000'000.0) return kAlexLpf60_40;
    if (hz > 2'500'000.0) return kAlexLpf80;
    return kAlexLpf160;
}

struct AlexWords {
    uint32_t alex0 = 0;
    uint32_t alex1 = 0;
};

/// The two words for receiving. rx1Hz and rx2Hz are the receivers on the first converter (0 = that receiver is not running);
/// antenna is 1, 2 or 3 (anything else means 1). A board without an Alex filter board gets zeros.
[[nodiscard]] constexpr AlexWords ReceiveAlexWords(uint8_t boardType, double rx1Hz, double rx2Hz, int antenna) {
    AlexWords w;
    if (!HasEarlierAlex(boardType) && !HasBandPassFilters(boardType)) return w;
    const double a = rx1Hz > 0.0 ? rx1Hz : rx2Hz;
    const double b = rx2Hz > 0.0 ? rx2Hz : a;
    w.alex0 = antenna == 3 ? kAlexAntenna3 : antenna == 2 ? kAlexAntenna2 : kAlexAntenna1;
    if (HasEarlierAlex(boardType)) {
        // Both receivers share the path: the high-pass must let the lower one through, the low-pass the higher one.
        w.alex0 |= AlexHighPass(std::min(a, b)) | AlexLowPass(std::max(a, b));
        return w;
    }
    // One band-pass filter serves both receivers: when they need different ones, it is bypassed so that both still hear.
    w.alex0 |= AlexBandPass(a) == AlexBandPass(b) ? AlexBandPass(a) : kAlexBpfBypass;
    if (AlexEnableMask(boardType) == 0x03) w.alex1 = kAlexBpfBypass;   // no receiver uses the second converter here
    return w;
}

}  // namespace hl2::protocol2
