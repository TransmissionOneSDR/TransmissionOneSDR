#include "hl2/jtty/jtty_fec.hpp"

#include <algorithm>
#include <bit>

namespace hl2::jtty {

const std::array<uint8_t, kSyncSymbols> kSyncPattern = {0, 2, 2, 3, 0, 0, 3, 2, 1, 3, 1, 2, 0};

namespace {

// Rate-1/2, constraint length 10 (memory 9, 512 states) tail-biting convolutional code with the standard maximum-free-
// distance generator pair (octal 1167 and 1545), and the 12-bit outer check x^12+x^11+x^3+x^2+x+1 (0x80F, leading term implicit).
constexpr int kMemory = 9;
constexpr int kStates = 1 << kMemory;
constexpr unsigned kRegisterMask = (1u << (kMemory + 1)) - 1u;
constexpr unsigned kGenerator0 = 01167;
constexpr unsigned kGenerator1 = 01545;
constexpr unsigned kCrcPolynomial = 0x80F;
constexpr unsigned kCrcTopBit = 1u << (kCrcBits - 1);
constexpr unsigned kCrcRegisterMask = (1u << kCrcBits) - 1u;
constexpr float kNegative = -1.0e30f;

int Parity(unsigned value) { return std::popcount(value) & 1; }

// Two coded bits -> one tone, Gray coded: 00 -> 0, 01 -> 1, 11 -> 2, 10 -> 3.
constexpr int ToneFromBits(int b0, int b1) { return b0 == 0 ? b1 : (b1 == 1 ? 2 : 3); }

// The tone each (previous-oldest-bit, state) transition sends: the register is the oldest bit dropped from the state above
// the nine bits of the new state.
struct IncomingTones {
    uint8_t tone[2][kStates];
    IncomingTones() {
        for (int state = 0; state < kStates; ++state) {
            for (int dropped = 0; dropped < 2; ++dropped) {
                const unsigned reg = static_cast<unsigned>(state) | (static_cast<unsigned>(dropped) << kMemory);
                tone[dropped][state] = static_cast<uint8_t>(ToneFromBits(Parity(reg & kGenerator0), Parity(reg & kGenerator1)));
            }
        }
    }
};

const IncomingTones& Tones() {
    static const IncomingTones table;
    return table;
}

// Division by the check polynomial, most significant bit first. Fed the 34 payload bits it leaves the 12 check bits in the
// register; fed all 46 bits (payload then check) it leaves zero when they agree.
unsigned CrcRegister(const uint8_t* bits, int count) {
    unsigned reg = 0;
    for (int i = 0; i < count; ++i) {
        reg ^= static_cast<unsigned>(bits[i] & 1u) << (kCrcBits - 1);
        reg = (reg & kCrcTopBit) ? ((reg << 1) ^ kCrcPolynomial) : (reg << 1);
        reg &= kCrcRegisterMask;
    }
    return reg;
}

} // namespace

std::array<uint8_t, kDataSymbols> EncodePayload(const Payload& payload) {
    std::array<uint8_t, kInfoBits> info{};
    std::copy(payload.begin(), payload.end(), info.begin());
    const unsigned crc = CrcRegister(info.data(), kPayloadBits);
    for (int i = 0; i < kCrcBits; ++i) info[kPayloadBits + i] = static_cast<uint8_t>((crc >> (kCrcBits - 1 - i)) & 1u);

    // Tail-biting start: the register begins holding the message's own last nine bits, so the end state equals the start state.
    unsigned state = 0;
    for (int t = 0; t < kMemory; ++t) state = ((state << 1) | info[kInfoBits - kMemory + t]) & (kStates - 1);

    std::array<uint8_t, kDataSymbols> tones{};
    for (int t = 0; t < kInfoBits; ++t) {
        const unsigned reg = ((state << 1) | info[t]) & kRegisterMask;
        tones[t] = static_cast<uint8_t>(ToneFromBits(Parity(reg & kGenerator0), Parity(reg & kGenerator1)));
        state = ((state << 1) | info[t]) & (kStates - 1);
    }
    return tones;
}

std::array<uint8_t, kFrameSymbols> EncodeFrame(const Payload& payload) {
    std::array<uint8_t, kFrameSymbols> frame{};
    std::copy(kSyncPattern.begin(), kSyncPattern.end(), frame.begin());
    const auto data = EncodePayload(payload);
    std::copy(data.begin(), data.end(), frame.begin() + kSyncSymbols);
    return frame;
}

bool InfoBitsPassCrc(const std::array<uint8_t, kInfoBits>& infoBits) { return CrcRegister(infoBits.data(), kInfoBits) == 0; }

std::vector<DecodedFrame> DecodeFrameEnergies(const std::array<std::array<float, 4>, kDataSymbols>& energies, int listSize) {
    listSize = std::max(1, listSize);
    const IncomingTones& tones = Tones();


    std::vector<float> previous(kStates, 0.0f), current(kStates, 0.0f);
    std::vector<std::array<uint8_t, kStates>> choice(kInfoBits);

    // Circular Viterbi (WAVA): run the trellis round the frame twice, so the second pass starts from the first pass's end
    // metrics, then keep the best paths that actually close (end where they began).
    for (int pass = 0; pass < 2; ++pass) {
        for (int t = 0; t < kInfoBits; ++t) {
            for (int s = 0; s < kStates; ++s) {
                const int base = s >> 1;
                const float m0 = previous[base] + energies[t][tones.tone[0][s]];
                const float m1 = previous[base | (1 << (kMemory - 1))] + energies[t][tones.tone[1][s]];
                if (m0 > m1) {
                    current[s] = m0;
                    choice[t][s] = 0;
                } else {
                    current[s] = m1;
                    choice[t][s] = 1;
                }
            }
            previous = current;
        }
    }

    struct Candidate {
        float metric = kNegative;
        std::array<uint8_t, kInfoBits> bits{};
    };
    std::vector<Candidate> best(static_cast<size_t>(listSize));

    for (int end = 0; end < kStates; ++end) {
        std::array<uint8_t, kInfoBits> bits{};
        int state = end;
        for (int t = kInfoBits - 1; t >= 0; --t) {
            bits[t] = static_cast<uint8_t>(state & 1);
            int parent = state >> 1;
            if (choice[t][state] == 1) parent |= 1 << (kMemory - 1);
            state = parent;
        }
        if (state != end) continue; // does not close the circle
        for (size_t l = 0; l < best.size(); ++l) {
            if (current[end] > best[l].metric) {
                for (size_t i = best.size() - 1; i > l; --i) best[i] = best[i - 1];
                best[l].metric = current[end];
                best[l].bits = bits;
                break;
            }
        }
    }

    std::vector<DecodedFrame> out;
    for (const auto& candidate : best) {
        if (candidate.metric <= -1.0e29f) continue;
        if (candidate.bits[kReservedBit - 1] != 0) continue;
        if (!InfoBitsPassCrc(candidate.bits)) continue;
        DecodedFrame frame;
        std::copy_n(candidate.bits.begin(), kPayloadBits, frame.payload.begin());
        frame.metric = candidate.metric;
        out.push_back(frame);
    }
    return out;
}

} // namespace hl2::jtty
