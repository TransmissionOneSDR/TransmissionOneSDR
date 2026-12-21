#include "hl2/wspr/wspr_fano.hpp"

#include <bit>
#include <cmath>
#include <vector>

namespace hl2::wspr {

namespace {

constexpr uint32_t kPoly1 = 0xf2d05351u;
constexpr uint32_t kPoly2 = 0xe4613c47u;
constexpr unsigned kBits = 81;
constexpr unsigned kTailBits = 31;

// The table is written with more digits than a float holds; rounding to float is intended.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4305)
#endif
const float kMetricTable[256] =
#include "wspr_metric_table.inc"
    ;
#ifdef _MSC_VER
#pragma warning(pop)
#endif

// Two coded bits for an encoder state: the POLY1 parity in the 2 bit, the POLY2 parity in the 1 bit.
inline unsigned EncodeSymbolPair(uint32_t encoderState) {
    return (static_cast<unsigned>(std::popcount(encoderState & kPoly1) & 1) << 1) | static_cast<unsigned>(std::popcount(encoderState & kPoly2) & 1);
}

struct Node {
    uint32_t encoderState = 0; // register of the bits chosen so far, newest in bit 0
    long gamma = 0;            // cumulative metric to this node
    int metrics[4] = {0, 0, 0, 0}; // branch metric for each possible transmitted symbol pair
    int bestTwo[2] = {0, 0};   // branch metrics of the two hypotheses at this node, best first
    int branch = 0;            // which of the two is being tried
};

} // namespace

FanoResult FanoDecode(const std::array<uint8_t, 162>& symbols, unsigned maxCyclesPerBit, int delta, double bias) {
    // Metric for sending a 0 / a 1 given the received soft symbol, scaled to integers.
    int metric[2][256];
    for (int i = 0; i < 256; ++i) {
        metric[0][i] = static_cast<int>(std::lround(10.0 * (kMetricTable[i] - bias)));
        metric[1][i] = static_cast<int>(std::lround(10.0 * (kMetricTable[255 - i] - bias)));
    }

    std::vector<Node> nodes(kBits + 1);
    Node* const last = &nodes[kBits - 1];
    Node* const tail = &nodes[kBits - kTailBits];

    // Every branch metric is worked out from the raw symbols once, here.
    for (unsigned t = 0; t < kBits; ++t) {
        const unsigned s0 = symbols[2 * t];
        const unsigned s1 = symbols[2 * t + 1];
        Node& n = nodes[t];
        n.metrics[0] = metric[0][s0] + metric[0][s1];
        n.metrics[1] = metric[0][s0] + metric[1][s1];
        n.metrics[2] = metric[1][s0] + metric[0][s1];
        n.metrics[3] = metric[1][s0] + metric[1][s1];
    }

    FanoResult result;
    Node* np = nodes.data();
    np->encoderState = 0;

    // Order the two hypotheses at the root: the 0 branch first, then the 1 branch. Both polynomials have an odd number of taps, so the
    // 1 branch sends the complement of the 0 branch's symbol pair (3 ^ pair).
    unsigned lsym = EncodeSymbolPair(np->encoderState);
    int m0 = np->metrics[lsym];
    int m1 = np->metrics[3 ^ lsym];
    if (m0 > m1) {
        np->bestTwo[0] = m0;
        np->bestTwo[1] = m1;
    } else {
        np->bestTwo[0] = m1;
        np->bestTwo[1] = m0;
        np->encoderState++; // the 1 branch is better: set the low bit
    }
    np->branch = 0;
    const unsigned long long maxCycles = static_cast<unsigned long long>(maxCyclesPerBit) * kBits;
    int threshold = 0;
    np->gamma = 0;

    unsigned long long i = 1;
    for (; i <= maxCycles; ++i) {
        // Look forward.
        const long ngamma = np->gamma + np->bestTwo[np->branch];
        if (ngamma >= threshold) {
            if (np->gamma < threshold + delta) {
                // First visit to this node: tighten the threshold as far as it will go.
                while (ngamma >= threshold + delta) threshold += delta;
            }
            np[1].gamma = ngamma;
            np[1].encoderState = np->encoderState << 1;
            if (++np == last + 1) break; // reached the end of the tree: done

            lsym = EncodeSymbolPair(np->encoderState);
            if (np >= tail) {
                // The tail is all zeros, so there is no 1 branch to try here.
                np->bestTwo[0] = np->metrics[lsym];
            } else {
                m0 = np->metrics[lsym];
                m1 = np->metrics[3 ^ lsym];
                if (m0 > m1) {
                    np->bestTwo[0] = m0;
                    np->bestTwo[1] = m1;
                } else {
                    np->bestTwo[0] = m1;
                    np->bestTwo[1] = m0;
                    np->encoderState++;
                }
            }
            np->branch = 0;
            continue;
        }
        // The threshold forbids going forward: look backward.
        for (;;) {
            if (np == nodes.data() || np[-1].gamma < threshold) {
                // Cannot back up either: relax the threshold and look forward again at the better branch.
                threshold -= delta;
                if (np->branch != 0) {
                    np->branch = 0;
                    np->encoderState ^= 1;
                }
                break;
            }
            // Back up one node; if it can try its other branch, do so.
            if (--np < tail && np->branch != 1) {
                np->branch++;
                np->encoderState ^= 1;
                break;
            }
        }
    }

    result.metric = static_cast<int>(np->gamma);
    result.cycles = static_cast<unsigned>(i + 1);
    result.success = (np == last + 1); // reached the end of the tree before the cycle limit
    // The decision at node t is the low bit of its encoder state on the final path.
    for (unsigned t = 0; t < kBits; ++t) result.bits[t] = (nodes[t].encoderState & 1u) != 0;
    return result;
}

void DeinterleaveSymbols(std::array<uint8_t, 162>& symbols) {
    std::array<uint8_t, 162> tmp{};
    unsigned p = 0;
    for (unsigned i = 0; p < 162 && i < 256; ++i) {
        unsigned j = 0;
        for (int b = 0; b < 8; ++b) j |= ((i >> b) & 1u) << (7 - b); // bit reversal of the 8-bit index
        if (j < 162) tmp[p++] = symbols[j];
    }
    symbols = tmp;
}

} // namespace hl2::wspr
