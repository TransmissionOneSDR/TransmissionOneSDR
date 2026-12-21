#include "hl2/wspr/wspr_osd.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numeric>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hl2::wspr {

namespace {

constexpr int N = 162;   // channel bits
constexpr int K = 50;    // information bits (the 31-bit zero tail carries none)

// A 162-bit word in three 64-bit pieces; bit i is channel bit i (0-based).
struct Word {
    uint64_t w[3] = {0, 0, 0};
    bool Bit(int i) const { return (w[i >> 6] >> (i & 63)) & 1u; }
    void Flip(int i) { w[i >> 6] ^= (uint64_t{1} << (i & 63)); }
    Word& operator^=(const Word& o) {
        for (int k = 0; k < 3; ++k) w[k] ^= o.w[k];
        return *this;
    }
    friend Word operator^(Word a, const Word& b) { return a ^= b; }
};

// Number of set bits among positions [from, from + count).
int CountBits(const Word& x, int from, int count) {
    int total = 0;
    for (int i = from; i < from + count; ++i) total += x.Bit(i) ? 1 : 0;
    return total;
}

// The next test pattern of the given weight (WSJT-X's nextpat). `mi` is 1-based, entries 1..K. iflag becomes the lowest set position, or
// -1 when the last pattern of this weight has been produced.
void NextPattern(std::array<uint8_t, K + 2>& mi, int order, int& iflag) {
    int ind = -1;
    for (int i = 1; i <= K - 1; ++i) {
        if (mi[static_cast<size_t>(i)] == 0 && mi[static_cast<size_t>(i + 1)] == 1) ind = i;
    }
    if (ind < 0) {
        iflag = ind;
        return;
    }
    std::array<uint8_t, K + 2> ms{};
    for (int i = 1; i <= ind - 1; ++i) ms[static_cast<size_t>(i)] = mi[static_cast<size_t>(i)];
    ms[static_cast<size_t>(ind)] = 1;
    ms[static_cast<size_t>(ind + 1)] = 0;
    if (ind + 1 < K) {
        int sum = 0;
        for (int i = 1; i <= K; ++i) sum += ms[static_cast<size_t>(i)];
        const int nz = order - sum;
        for (int i = K - nz + 1; i <= K; ++i) ms[static_cast<size_t>(i)] = 1;
    }
    mi = ms;
    for (int i = 1; i <= K; ++i) {
        if (mi[static_cast<size_t>(i)] == 1) {
            iflag = i;
            break;
        }
    }
}

uint64_t MaskOf(const std::array<uint8_t, K + 2>& m) {
    uint64_t mask = 0;
    for (int i = 1; i <= K; ++i) {
        if (m[static_cast<size_t>(i)]) mask |= uint64_t{1} << (i - 1);
    }
    return mask;
}

// The (162,50) generator matrix: the first row is the code's impulse response (64 taps), each later row is it moved along by two bits.
std::array<std::array<uint8_t, N>, K> GeneratorMatrix() {
    static constexpr uint8_t gg[64] = {1, 1, 0, 1, 0, 1, 0, 0, 1, 0, 0, 0, 1, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0, 1, 1, 1, 0, 1, 1, 0, 0, 0,
                                       0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 1, 1, 1, 1, 1, 1};
    std::array<std::array<uint8_t, N>, K> gen{};
    for (int j = 0; j < 64; ++j) gen[0][static_cast<size_t>(j)] = gg[j];
    for (int r = 1; r < K; ++r) {
        for (int j = 0; j < N; ++j) gen[static_cast<size_t>(r)][static_cast<size_t>(j)] = gen[static_cast<size_t>(r - 1)][static_cast<size_t>((j - 2 + N) % N)];
    }
    return gen;
}

} // namespace

OsdResult OsdDecode(const std::array<uint8_t, 162>& symbols, int depth) {
    static const auto gen = GeneratorMatrix();

    std::array<float, N> rx{};
    std::array<float, N> absrx{};
    std::array<uint8_t, N> hdec{};
    for (int i = 0; i < N; ++i) {
        rx[static_cast<size_t>(i)] = (static_cast<float>(symbols[static_cast<size_t>(i)]) - 128.0f) / 127.0f;
        hdec[static_cast<size_t>(i)] = rx[static_cast<size_t>(i)] >= 0.0f ? 1 : 0;
        absrx[static_cast<size_t>(i)] = std::fabs(rx[static_cast<size_t>(i)]);
    }

    // Columns in order of decreasing reliability.
    std::array<int, N> order{};
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return absrx[static_cast<size_t>(a)] < absrx[static_cast<size_t>(b)]; });
    std::array<int, N> indices{};
    for (int i = 0; i < N; ++i) indices[static_cast<size_t>(i)] = order[static_cast<size_t>(N - 1 - i)];

    std::array<std::array<uint8_t, N>, K> g{};
    for (int r = 0; r < K; ++r) {
        for (int i = 0; i < N; ++i) g[static_cast<size_t>(r)][static_cast<size_t>(i)] = gen[static_cast<size_t>(r)][static_cast<size_t>(indices[static_cast<size_t>(i)])];
    }

    // Gaussian elimination so the K most reliable columns form an identity (looking up to 20 columns further for a pivot).
    for (int id = 0; id < K; ++id) {
        for (int icol = id; icol < std::min(K + 20, N); ++icol) {
            if (g[static_cast<size_t>(id)][static_cast<size_t>(icol)] != 1) continue;
            if (icol != id) {
                for (int r = 0; r < K; ++r) std::swap(g[static_cast<size_t>(r)][static_cast<size_t>(id)], g[static_cast<size_t>(r)][static_cast<size_t>(icol)]);
                std::swap(indices[static_cast<size_t>(id)], indices[static_cast<size_t>(icol)]);
            }
            for (int ii = 0; ii < K; ++ii) {
                if (ii != id && g[static_cast<size_t>(ii)][static_cast<size_t>(id)] == 1) {
                    for (int j = 0; j < N; ++j) g[static_cast<size_t>(ii)][static_cast<size_t>(j)] ^= g[static_cast<size_t>(id)][static_cast<size_t>(j)];
                }
            }
            break;
        }
    }

    // Row r of the reduced matrix as a word: what message bit r contributes to the codeword.
    std::array<Word, K> rows{};
    for (int r = 0; r < K; ++r) {
        for (int j = 0; j < N; ++j) {
            if (g[static_cast<size_t>(r)][static_cast<size_t>(j)]) rows[static_cast<size_t>(r)].Flip(j);
        }
    }
    auto encode = [&](uint64_t message) {
        Word cw;
        for (int r = 0; r < K; ++r) {
            if ((message >> r) & 1u) cw ^= rows[static_cast<size_t>(r)];
        }
        return cw;
    };

    // Received data in the new bit order.
    Word hd;
    std::array<float, N> ab{};
    for (int i = 0; i < N; ++i) {
        if (hdec[static_cast<size_t>(indices[static_cast<size_t>(i)])]) hd.Flip(i);
        ab[static_cast<size_t>(i)] = absrx[static_cast<size_t>(indices[static_cast<size_t>(i)])];
    }
    auto distance = [&](const Word& c) {
        float d = 0.0f;
        const Word x = c ^ hd;
        for (int i = 0; i < N; ++i) {
            if (x.Bit(i)) d += ab[static_cast<size_t>(i)];
        }
        return d;
    };
    auto hard = [&](const Word& c) { return CountBits(c ^ hd, 0, N); };
    auto parityWeight = [&](const Word& e) {   // sum of reliabilities over the parity positions flagged in e
        float d = 0.0f;
        for (int i = K; i < N; ++i) {
            if (e.Bit(i)) d += ab[static_cast<size_t>(i)];
        }
        return d;
    };
    auto parityOnly = [&](Word e) {
        e.w[0] &= ~((uint64_t{1} << K) - 1);   // K = 50 < 64: clear the information positions
        return e;
    };

    uint64_t m0 = 0;
    for (int i = 0; i < K; ++i) {
        if (hd.Bit(i)) m0 |= uint64_t{1} << i;
    }
    Word c0 = encode(m0);
    Word best = c0;
    int nhardmin = hard(c0);
    float dmin = distance(c0);

    int nord = 0, npre1 = 0, npre2 = 0, nt = 66, ntheta = 0, ntau = 0;
    const int ndeep = std::min(depth, 5);
    switch (ndeep) {
        case 1: nord = 1; npre1 = 0; npre2 = 0; ntheta = 16; break;
        case 2: nord = 1; npre1 = 1; npre2 = 0; ntheta = 22; ntau = 16; break;
        case 3: nord = 1; npre1 = 1; npre2 = 1; ntheta = 22; ntau = 16; break;
        case 4: nord = 2; npre1 = 1; npre2 = 1; ntheta = 22; ntau = 16; break;
        case 5: nord = 3; npre1 = 1; npre2 = 1; ntheta = 22; ntau = 16; break;
        default: break;
    }

    if (ndeep >= 1) {
        for (int iorder = 1; iorder <= nord; ++iorder) {
            std::array<uint8_t, K + 2> misub{};
            for (int i = K - iorder + 1; i <= K; ++i) misub[static_cast<size_t>(i)] = 1;
            int iflag = K - iorder + 1;
            while (iflag >= 0) {
                const int iend = (iorder == nord && npre1 == 0) ? iflag : 1;
                float d1 = 0.0f;
                Word e2sub;
                for (int n1 = iflag; n1 >= iend; --n1) {
                    std::array<uint8_t, K + 2> mi = misub;
                    mi[static_cast<size_t>(n1)] = 1;
                    const uint64_t me = m0 ^ MaskOf(mi);
                    Word e2;
                    int nd1Kpt;
                    if (n1 == iflag) {
                        const Word ce = encode(me);
                        e2sub = parityOnly(ce ^ hd);
                        e2 = e2sub;
                        nd1Kpt = CountBits(e2sub, K, nt) + 1;
                        d1 = 0.0f;
                        for (int i = 0; i < K; ++i) {
                            if ((((me >> i) & 1u) != 0) != hd.Bit(i)) d1 += ab[static_cast<size_t>(i)];
                        }
                    } else {
                        e2 = e2sub ^ parityOnly(rows[static_cast<size_t>(n1 - 1)]);
                        nd1Kpt = CountBits(e2, K, nt) + 2;
                    }
                    if (nd1Kpt <= ntheta) {
                        const Word ce = encode(me);
                        float dd;
                        if (n1 == iflag) dd = d1 + parityWeight(e2sub);
                        else dd = d1 + ((ce.Bit(n1 - 1) != hd.Bit(n1 - 1)) ? ab[static_cast<size_t>(n1 - 1)] : 0.0f) + parityWeight(e2);
                        if (dd < dmin) {
                            dmin = dd;
                            best = ce;
                            nhardmin = hard(ce);
                        }
                    }
                }
                NextPattern(misub, iorder, iflag);
            }
        }

        if (npre2 == 1) {
            // Index every pair of message bits by the first `ntau` parity bits they would disturb, then look up the pairs that would
            // cancel a given parity error pattern.
            std::vector<std::pair<int, int>> pairs;
            std::unordered_map<uint32_t, std::vector<int>> chains;
            pairs.reserve(static_cast<size_t>(K) * (K - 1) / 2);
            auto patternOf = [&](const Word& w, int offset) {
                uint32_t p = 0;
                for (int t = 0; t < ntau; ++t) {
                    if (w.Bit(offset + t)) p |= uint32_t{1} << (ntau - 1 - t);
                }
                return p;
            };
            for (int i1 = K; i1 >= 1; --i1) {
                for (int i2 = i1 - 1; i2 >= 1; --i2) {
                    pairs.emplace_back(i1, i2);
                    chains[patternOf(rows[static_cast<size_t>(i1 - 1)] ^ rows[static_cast<size_t>(i2 - 1)], K)].push_back(static_cast<int>(pairs.size()) - 1);
                }
            }
            long lastPattern = -1;
            int nextInChain = -1;
            const std::vector<int>* activeChain = nullptr;
            auto fetch = [&](uint32_t pattern, int& in1, int& in2) {
                const auto it = chains.find(pattern);
                const std::vector<int>* chain = it == chains.end() ? nullptr : &it->second;
                if (lastPattern != static_cast<long>(pattern) && chain) {
                    in1 = pairs[static_cast<size_t>((*chain)[0])].first;
                    in2 = pairs[static_cast<size_t>((*chain)[0])].second;
                    activeChain = chain;
                    nextInChain = chain->size() > 1 ? 1 : -1;
                } else if (lastPattern == static_cast<long>(pattern) && nextInChain >= 0 && activeChain) {
                    in1 = pairs[static_cast<size_t>((*activeChain)[static_cast<size_t>(nextInChain)])].first;
                    in2 = pairs[static_cast<size_t>((*activeChain)[static_cast<size_t>(nextInChain)])].second;
                    nextInChain = nextInChain + 1 < static_cast<int>(activeChain->size()) ? nextInChain + 1 : -1;
                } else {
                    in1 = in2 = -1;
                    nextInChain = -1;
                }
                lastPattern = static_cast<long>(pattern);
            };

            std::array<uint8_t, K + 2> misub{};
            for (int i = K - nord + 1; i <= K; ++i) misub[static_cast<size_t>(i)] = 1;
            int iflag = K - nord + 1;
            while (iflag >= 0) {
                const uint64_t me = m0 ^ MaskOf(misub);
                const Word ce = encode(me);
                const Word e2sub = parityOnly(ce ^ hd);
                for (int i2 = 0; i2 <= ntau; ++i2) {
                    Word r2 = e2sub;
                    if (i2 > 0) r2.Flip(K + i2 - 1);
                    const uint32_t pattern = patternOf(r2, K);
                    for (;;) {
                        int in1 = -1, in2 = -1;
                        fetch(pattern, in1, in2);
                        if (!(in1 > 0 && in2 > 0)) break;
                        std::array<uint8_t, K + 2> mi = misub;
                        mi[static_cast<size_t>(in1)] = 1;
                        mi[static_cast<size_t>(in2)] = 1;
                        const uint64_t mask = MaskOf(mi);
                        if (std::popcount(mask) < nord + npre1 + npre2) break;   // the reference's `cycle`: on to the next i2
                        const Word cand = encode(m0 ^ mask);
                        const float dd = distance(cand);
                        if (dd < dmin) {
                            dmin = dd;
                            best = cand;
                            nhardmin = hard(cand);
                        }
                    }
                }
                NextPattern(misub, nord, iflag);
            }
        }
    }

    OsdResult out;
    for (int i = 0; i < N; ++i) out.codeword[static_cast<size_t>(indices[static_cast<size_t>(i)])] = best.Bit(i) ? 1 : 0;
    out.hardErrors = nhardmin;
    out.distance = dmin;
    return out;
}

} // namespace hl2::wspr
