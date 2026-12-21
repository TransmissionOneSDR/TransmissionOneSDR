// One-off diagnostic tool: analyzes a real packet capture of the ACTUAL
// Thetis-HL2 application talking to a real Hermes Lite 2, to determine the
// genuine wire layout of one C&C register (default 0x09 - PA enable / TX
// drive level / Mic Boost) as REAL ground truth. Per the user's standing
// rule: this project's protocol work must match Thetis-HL2's real behavior
// exactly, not source-reading assumptions about it - see docs/architecture.md
// item 25 for the specific discrepancy this tool exists to resolve.
//
// Input: a text file, one line per captured PC-to-radio Metis frame:
//   <time_relative>\t<1032-byte frame as hex>
// produced via:
//   tshark -r capture.pcapng \
//     -Y "ip.dst==<radio-ip> && udp.dstport==1024 && udp.length==1040" \
//     -T fields -e frame.time_relative -e data.data > frames.txt
//
// Frame layout (see include/hl2/protocol/metis_frames.hpp,
// MetisEndpointFrame::Build, which produces the byte-identical wire format
// for the same protocol): 8-byte header (EF FE 01 02 + 4-byte sequence),
// then two 512-byte chunks, each 3 sync bytes (7F 7F 7F) + 5-byte C&C
// (C0-C4) + 504-byte sample area. C0's bit 0 is MOX; bits [7:1] select the
// register address (see command_control_frame.hpp).
//
// Unlike this app's own MetisEndpointFrame::Build (which always repeats the
// SAME C&C write in both chunks, a documented simplification), real Thetis
// may use the two chunks to carry two DIFFERENT register writes per frame -
// so both chunks are decoded independently here.
//
// This tool does no FFT/DSP - it just extracts and decodes register-write
// bytes, deduplicated so only genuine CHANGES print (register writes are
// resent continuously as keep-alives, so a raw dump would be thousands of
// near-identical lines). Correlate the printed timestamps against a manual
// log of what you changed in Thetis's own UI (PA/TX key, Mic Boost, TX
// Drive Level) and when, to determine which bits really move.

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

uint8_t HexNibble(char c) {
    if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
    if (c >= 'a' && c <= 'f') return static_cast<uint8_t>(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return static_cast<uint8_t>(c - 'A' + 10);
    return 0;
}

std::vector<uint8_t> HexToBytes(const std::string& hex) {
    std::vector<uint8_t> bytes(hex.size() / 2);
    for (size_t i = 0; i < bytes.size(); i++)
        bytes[i] = static_cast<uint8_t>((HexNibble(hex[2 * i]) << 4) | HexNibble(hex[2 * i + 1]));
    return bytes;
}

std::string ToBinary(uint8_t b) {
    std::string s(8, '0');
    for (int i = 0; i < 8; i++)
        if (b & (1 << (7 - i))) s[static_cast<size_t>(i)] = '1';
    return s;
}

struct RegisterWrite {
    bool mox = false;
    uint8_t regAddr = 0;
    std::array<uint8_t, 4> c{}; // C1..C4

    bool operator==(const RegisterWrite& other) const {
        return mox == other.mox && regAddr == other.regAddr && c == other.c;
    }
};

// Decodes one candidate hypothesis for register 0x09's layout and prints a
// short annotation. Both hypotheses are printed side by side for every
// change so the real capture data (not either guess) settles which is right.
void PrintReg09Decode(const RegisterWrite& w) {
    // Hypothesis A: this project's CURRENT code (command_control_frame.hpp
    // SetAntennaAndPaState) - PA enable = bit19 (C2 bit3, 0x08), Antenna-
    // Always-RX = bit18 (C2 bit2, 0x04), TX drive level = C1's upper nibble.
    bool paA = (w.c[1] & 0x08) != 0;
    bool antAlwaysRxA = (w.c[1] & 0x04) != 0;
    int driveA = (w.c[0] >> 4) & 0x0F;

    // Hypothesis B: real Thetis layout as read from its own source
    // (WriteMainLoop_HL2, networkproto1.c) - C1 = TX drive level as a WHOLE
    // byte, C2 = mic_boost/line_in bits (exact bit unconfirmed from source
    // alone), C3 bit7 (0x80) = PA enable + remaining C3 bits = HPF selects,
    // C4 = LPF selects.
    bool paB = (w.c[2] & 0x80) != 0;
    int driveB = w.c[0];

    std::printf(
        "    [hypothesis A: this app's code]  PA=%s AntAlwaysRx=%s driveLevel(nibble)=%d\n",
        paA ? "ON" : "off", antAlwaysRxA ? "ON" : "off", driveA);
    std::printf(
        "    [hypothesis B: Thetis source]    PA(C3 bit7)=%s driveLevel(whole C1)=%d  C2(mic_boost?)=0x%02X  C4(LPF?)=0x%02X\n",
        paB ? "ON" : "off", driveB, w.c[1], w.c[3]);

    // Thetis's OLDER, generic Alex.cs filter-board path also writes
    // register 0x09 unconditionally on every board type (SetAlexHPFBits ->
    // C0 |= 0x12), hardcoding the "Alex manual mode" bit into bit 22 (C2
    // bit 6, 0x40) on every write it makes - see docs/architecture.md item
    // 25's cross-reference to the PureSignal research. That path is
    // believed inert on real HL2 gateware, but if it's still LIVE on the
    // wire (this bit set) its bits are interleaved with whichever real
    // HL2-specific write (PA/drive/Mic Boost) last hit Thetis's own sticky-
    // register resend state - mentally subtract this bit out before trusting
    // hypothesis B's C2/C3/C4 reads.
    if (w.c[1] & 0x40) {
        std::printf(
            "    [!] C2 bit6 (0x40) set - legacy Alex.cs HPF-relay path (believed inert on HL2) "
            "appears to be LIVE in this capture, not just hypothesis B's HL2-specific writer. "
            "See docs/architecture.md item 25.\n");
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "Usage: register_capture_analyzer <frames.txt> [register_hex, default 09]\n");
        return 1;
    }

    uint8_t targetReg = 0x09;
    if (argc >= 3) {
        targetReg = static_cast<uint8_t>(std::stoul(argv[2], nullptr, 16));
    }

    std::ifstream in(argv[1]);
    if (!in) {
        std::fprintf(stderr, "Could not open %s\n", argv[1]);
        return 1;
    }

    std::printf("Watching register 0x%02X, deduplicated (only genuine changes printed)\n\n", targetReg);

    // One "last seen" slot per chunk index (0 = first chunk, 1 = second),
    // since real Thetis may write different registers per chunk.
    std::array<std::optional<RegisterWrite>, 2> lastSeen{};
    uint64_t totalFrames = 0, matchingWrites = 0, printedChanges = 0;

    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        auto tab = line.find('\t');
        if (tab == std::string::npos) continue;

        double timeRel = std::stod(line.substr(0, tab));
        std::string hex = line.substr(tab + 1);
        auto bytes = HexToBytes(hex);
        if (bytes.size() != 1032) continue; // truncated/malformed line - skip
        totalFrames++;

        for (int chunk = 0; chunk < 2; chunk++) {
            size_t offset = 8 + static_cast<size_t>(chunk) * 512;
            if (bytes[offset] != 0x7F || bytes[offset + 1] != 0x7F || bytes[offset + 2] != 0x7F) continue;

            uint8_t c0 = bytes[offset + 3];
            RegisterWrite w;
            w.mox = (c0 & 0x01) != 0;
            w.regAddr = (c0 >> 1) & 0x7F;
            w.c[0] = bytes[offset + 4];
            w.c[1] = bytes[offset + 5];
            w.c[2] = bytes[offset + 6];
            w.c[3] = bytes[offset + 7];

            if (w.regAddr != targetReg) continue;
            matchingWrites++;

            if (lastSeen[static_cast<size_t>(chunk)].has_value() && *lastSeen[static_cast<size_t>(chunk)] == w) continue;
            lastSeen[static_cast<size_t>(chunk)] = w;
            printedChanges++;

            std::printf(
                "t=%9.3fs  chunk%d  MOX=%d  C1=%02X C2=%02X C3=%02X C4=%02X  (%s %s %s %s)\n",
                timeRel, chunk, w.mox ? 1 : 0, w.c[0], w.c[1], w.c[2], w.c[3],
                ToBinary(w.c[0]).c_str(), ToBinary(w.c[1]).c_str(), ToBinary(w.c[2]).c_str(), ToBinary(w.c[3]).c_str());
            if (targetReg == 0x09) PrintReg09Decode(w);
        }
    }

    std::printf(
        "\n%llu frames scanned, %llu writes to register 0x%02X seen, %llu distinct changes printed.\n",
        static_cast<unsigned long long>(totalFrames), static_cast<unsigned long long>(matchingWrites),
        targetReg, static_cast<unsigned long long>(printedChanges));
    if (matchingWrites == 0) {
        std::fprintf(
            stderr,
            "\nNo writes to register 0x%02X found in this capture - either Thetis never wrote it during the "
            "capture window, or the tshark filter/interface missed PC-to-radio traffic. Try toggling the "
            "relevant Thetis control (PA/TX key, Mic Boost, TX Drive Level) again during a fresh capture.\n",
            targetReg);
    }
    return 0;
}
