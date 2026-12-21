#include "hl2/jt/jt_codec.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hl2::jt {

// ====================================================================================================================================
// Reed-Solomon (63,12) over GF(64): symbol size 6, field polynomial 0x43, first root alpha^3, primitive element step 1, 51 parity symbols.
// ====================================================================================================================================
namespace {

constexpr int kNN = 63;
constexpr int kNRoots = 51;
constexpr int kFcr = 3;
constexpr int kPrim = 1;
constexpr int kA0 = kNN;   // the "index" of zero

struct Gf64 {
    std::array<int, kNN + 1> alphaTo{};
    std::array<int, kNN + 1> indexOf{};
    std::array<int, kNRoots + 1> genpoly{};
    Gf64() {
        indexOf[0] = kA0;
        alphaTo[kA0] = 0;
        int sr = 1;
        for (int i = 0; i < kNN; ++i) {
            indexOf[static_cast<size_t>(sr)] = i;
            alphaTo[static_cast<size_t>(i)] = sr;
            sr <<= 1;
            if (sr & (1 << 6)) sr ^= 0x43;
            sr &= kNN;
        }
        genpoly[0] = 1;
        int root = kFcr * kPrim;
        for (int i = 0; i < kNRoots; ++i, root += kPrim) {
            genpoly[static_cast<size_t>(i) + 1] = 1;
            for (int j = i; j > 0; --j) {
                if (genpoly[static_cast<size_t>(j)] != 0) {
                    genpoly[static_cast<size_t>(j)] = genpoly[static_cast<size_t>(j) - 1] ^ alphaTo[static_cast<size_t>(Mod(indexOf[static_cast<size_t>(genpoly[static_cast<size_t>(j)])] + root))];
                } else {
                    genpoly[static_cast<size_t>(j)] = genpoly[static_cast<size_t>(j) - 1];
                }
            }
            genpoly[0] = alphaTo[static_cast<size_t>(Mod(indexOf[static_cast<size_t>(genpoly[0])] + root))];
        }
        for (int i = 0; i <= kNRoots; ++i) genpoly[static_cast<size_t>(i)] = indexOf[static_cast<size_t>(genpoly[static_cast<size_t>(i)])];
    }
    static int Mod(int x) {
        while (x >= kNN) {
            x -= kNN;
            x = (x >> 6) + (x & kNN);
        }
        return x;
    }
};

const Gf64& Field() {
    static const Gf64 field;
    return field;
}

// Karn's encoder: data[0..11] (highest order first) -> parity bb[0..50].
void RsEncodeInt(const std::array<int, 12>& data, std::array<int, kNRoots>& bb) {
    const Gf64& g = Field();
    bb.fill(0);
    for (int i = 0; i < kNN - kNRoots; ++i) {
        const int feedback = g.indexOf[static_cast<size_t>(data[static_cast<size_t>(i)] ^ bb[0])];
        if (feedback != kA0) {
            for (int j = 1; j < kNRoots; ++j) bb[static_cast<size_t>(j)] ^= g.alphaTo[static_cast<size_t>(Gf64::Mod(feedback + g.genpoly[static_cast<size_t>(kNRoots - j)]))];
        }
        std::memmove(&bb[0], &bb[1], sizeof(int) * (kNRoots - 1));
        bb[kNRoots - 1] = feedback != kA0 ? g.alphaTo[static_cast<size_t>(Gf64::Mod(feedback + g.genpoly[0]))] : 0;
    }
}

// Karn's decoder (errors and erasures): corrects data[0..62] in place; returns the number of corrected symbols or -1.
int RsDecodeInt(std::array<int, kNN>& data, const std::vector<int>& erasPos) {
    const Gf64& g = Field();
    const int noEras = static_cast<int>(erasPos.size());
    int degLambda = 0, el = 0, degOmega = 0;
    std::array<int, kNRoots + 1> lambda{}, b{}, t{}, omega{}, reg{};
    std::array<int, kNRoots> s{}, root{}, loc{};
    int count = 0;
    for (int i = 0; i < kNRoots; ++i) s[static_cast<size_t>(i)] = data[0];
    for (int j = 1; j < kNN; ++j) {
        for (int i = 0; i < kNRoots; ++i) {
            if (s[static_cast<size_t>(i)] == 0) {
                s[static_cast<size_t>(i)] = data[static_cast<size_t>(j)];
            } else {
                s[static_cast<size_t>(i)] = data[static_cast<size_t>(j)] ^ g.alphaTo[static_cast<size_t>(Gf64::Mod(g.indexOf[static_cast<size_t>(s[static_cast<size_t>(i)])] + (kFcr + i) * kPrim))];
            }
        }
    }
    int synError = 0;
    for (int i = 0; i < kNRoots; ++i) {
        synError |= s[static_cast<size_t>(i)];
        s[static_cast<size_t>(i)] = g.indexOf[static_cast<size_t>(s[static_cast<size_t>(i)])];
    }
    if (!synError) return 0;   // a codeword already
    lambda.fill(0);
    lambda[0] = 1;
    if (noEras > 0) {
        lambda[1] = g.alphaTo[static_cast<size_t>(Gf64::Mod(kPrim * (kNN - 1 - erasPos[0])))];
        for (int i = 1; i < noEras; ++i) {
            const int u = Gf64::Mod(kPrim * (kNN - 1 - erasPos[static_cast<size_t>(i)]));
            for (int j = i + 1; j > 0; --j) {
                const int tmp = g.indexOf[static_cast<size_t>(lambda[static_cast<size_t>(j) - 1])];
                if (tmp != kA0) lambda[static_cast<size_t>(j)] ^= g.alphaTo[static_cast<size_t>(Gf64::Mod(u + tmp))];
            }
        }
    }
    for (int i = 0; i < kNRoots + 1; ++i) b[static_cast<size_t>(i)] = g.indexOf[static_cast<size_t>(lambda[static_cast<size_t>(i)])];
    int r = noEras;
    el = noEras;
    while (++r <= kNRoots) {
        int discr = 0;
        for (int i = 0; i < r; ++i) {
            if (lambda[static_cast<size_t>(i)] != 0 && s[static_cast<size_t>(r - i - 1)] != kA0) {
                discr ^= g.alphaTo[static_cast<size_t>(Gf64::Mod(g.indexOf[static_cast<size_t>(lambda[static_cast<size_t>(i)])] + s[static_cast<size_t>(r - i - 1)]))];
            }
        }
        discr = g.indexOf[static_cast<size_t>(discr)];
        if (discr == kA0) {
            std::memmove(&b[1], &b[0], sizeof(int) * kNRoots);
            b[0] = kA0;
        } else {
            t[0] = lambda[0];
            for (int i = 0; i < kNRoots; ++i) {
                if (b[static_cast<size_t>(i)] != kA0) t[static_cast<size_t>(i) + 1] = lambda[static_cast<size_t>(i) + 1] ^ g.alphaTo[static_cast<size_t>(Gf64::Mod(discr + b[static_cast<size_t>(i)]))];
                else t[static_cast<size_t>(i) + 1] = lambda[static_cast<size_t>(i) + 1];
            }
            if (2 * el <= r + noEras - 1) {
                el = r + noEras - el;
                for (int i = 0; i <= kNRoots; ++i) {
                    b[static_cast<size_t>(i)] = lambda[static_cast<size_t>(i)] == 0 ? kA0 : Gf64::Mod(g.indexOf[static_cast<size_t>(lambda[static_cast<size_t>(i)])] - discr + kNN);
                }
            } else {
                std::memmove(&b[1], &b[0], sizeof(int) * kNRoots);
                b[0] = kA0;
            }
            lambda = t;
        }
    }
    degLambda = 0;
    for (int i = 0; i < kNRoots + 1; ++i) {
        lambda[static_cast<size_t>(i)] = g.indexOf[static_cast<size_t>(lambda[static_cast<size_t>(i)])];
        if (lambda[static_cast<size_t>(i)] != kA0) degLambda = i;
    }
    std::memcpy(&reg[1], &lambda[1], sizeof(int) * kNRoots);
    count = 0;
    for (int i = 1, k = 1 - 1; i <= kNN; ++i, k = Gf64::Mod(k + 1)) {
        int q = 1;
        for (int j = degLambda; j > 0; --j) {
            if (reg[static_cast<size_t>(j)] != kA0) {
                reg[static_cast<size_t>(j)] = Gf64::Mod(reg[static_cast<size_t>(j)] + j);
                q ^= g.alphaTo[static_cast<size_t>(reg[static_cast<size_t>(j)])];
            }
        }
        if (q != 0) continue;
        root[static_cast<size_t>(count)] = i;
        loc[static_cast<size_t>(count)] = k;
        if (++count == degLambda) break;
    }
    if (degLambda != count) return -1;
    degOmega = degLambda - 1;
    for (int i = 0; i <= degOmega; ++i) {
        int tmp = 0;
        for (int j = i; j >= 0; --j) {
            if (s[static_cast<size_t>(i - j)] != kA0 && lambda[static_cast<size_t>(j)] != kA0) tmp ^= g.alphaTo[static_cast<size_t>(Gf64::Mod(s[static_cast<size_t>(i - j)] + lambda[static_cast<size_t>(j)]))];
        }
        omega[static_cast<size_t>(i)] = g.indexOf[static_cast<size_t>(tmp)];
    }
    for (int j = count - 1; j >= 0; --j) {
        int num1 = 0;
        for (int i = degOmega; i >= 0; --i) {
            if (omega[static_cast<size_t>(i)] != kA0) num1 ^= g.alphaTo[static_cast<size_t>(Gf64::Mod(omega[static_cast<size_t>(i)] + i * root[static_cast<size_t>(j)]))];
        }
        const int num2 = g.alphaTo[static_cast<size_t>(Gf64::Mod(root[static_cast<size_t>(j)] * (kFcr - 1) + kNN))];
        int den = 0;
        for (int i = std::min(degLambda, kNRoots - 1) & ~1; i >= 0; i -= 2) {
            if (lambda[static_cast<size_t>(i) + 1] != kA0) den ^= g.alphaTo[static_cast<size_t>(Gf64::Mod(lambda[static_cast<size_t>(i) + 1] + i * root[static_cast<size_t>(j)]))];
        }
        if (den == 0) return -1;
        if (num1 != 0) data[static_cast<size_t>(loc[static_cast<size_t>(j)])] ^= g.alphaTo[static_cast<size_t>(Gf64::Mod(g.indexOf[static_cast<size_t>(num1)] + g.indexOf[static_cast<size_t>(num2)] + kNN - g.indexOf[static_cast<size_t>(den)]))];
    }
    return count;
}

// A word is six bits; JT65 symbols and the message words are the same thing.
} // namespace

std::array<int, 63> Jt65ReedSolomonEncode(const MessageWords& words) {
    std::array<int, 12> dat1{};
    for (int i = 0; i < 12; ++i) dat1[static_cast<size_t>(i)] = words[static_cast<size_t>(11 - i)];   // reversed for the Karn codec
    std::array<int, kNRoots> parity{};
    RsEncodeInt(dat1, parity);
    std::array<int, 63> sent{};
    for (int i = 0; i < 51; ++i) sent[static_cast<size_t>(50 - i)] = parity[static_cast<size_t>(i)];
    for (int i = 0; i < 12; ++i) sent[static_cast<size_t>(i) + 51] = dat1[static_cast<size_t>(11 - i)];
    return sent;
}

std::optional<Jt65Decoded> Jt65ReedSolomonDecode(const std::array<int, 63>& received, const std::vector<int>& erasures) {
    std::array<int, kNN> recd{};
    for (int i = 0; i < 12; ++i) recd[static_cast<size_t>(i)] = received[static_cast<size_t>(62 - i)] & 63;
    for (int i = 0; i < 51; ++i) recd[static_cast<size_t>(12 + i)] = received[static_cast<size_t>(50 - i)] & 63;
    std::vector<int> era;
    for (int p : erasures) {
        if (p < 0 || p > 62) continue;
        era.push_back(p >= 51 ? 62 - p : 12 + (50 - p));   // the same positions in the codec's order
    }
    if (era.size() > static_cast<size_t>(kNRoots)) return std::nullopt;
    const int nerr = RsDecodeInt(recd, era);
    if (nerr < 0) return std::nullopt;
    Jt65Decoded out;
    for (int i = 0; i < 12; ++i) out.words[static_cast<size_t>(i)] = static_cast<uint8_t>(recd[static_cast<size_t>(11 - i)] & 63);
    out.errors = nerr;
    return out;
}

const std::array<int, 126>& Jt65SyncVector() {
    static const std::array<int, 126> nprc = {
        1, 0, 0, 1, 1, 0, 0, 0, 1, 1, 1, 1, 1, 1, 0, 1, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 1, 0, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 1,
        0, 1, 1, 0, 1, 1, 1, 1, 0, 0, 0, 1, 1, 0, 1, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 1, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1,
        1, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 1, 1,
        1, 1, 1, 1, 1, 1};
    return nprc;
}

void Jt65Interleave(std::array<int, 63>& d) {
    std::array<int, 63> out{};
    for (int i = 0; i <= 6; ++i) {
        for (int j = 0; j <= 8; ++j) out[static_cast<size_t>(j + 9 * i)] = d[static_cast<size_t>(i + 7 * j)];
    }
    d = out;
}

void Jt65Deinterleave(std::array<int, 63>& d) {
    std::array<int, 63> out{};
    for (int i = 0; i <= 6; ++i) {
        for (int j = 0; j <= 8; ++j) out[static_cast<size_t>(i + 7 * j)] = d[static_cast<size_t>(j + 9 * i)];
    }
    d = out;
}

std::array<int, 126> Jt65Tones(const MessageWords& words) {
    std::array<int, 63> sent = Jt65ReedSolomonEncode(words);
    Jt65Interleave(sent);
    for (int& v : sent) v ^= (v >> 1);   // Gray code
    std::array<int, 126> tones{};
    const auto& nprc = Jt65SyncVector();
    int k = 0;
    for (int j = 0; j < 126; ++j) {
        if (nprc[static_cast<size_t>(j)] == 0) tones[static_cast<size_t>(j)] = sent[static_cast<size_t>(k++)] + 2;
        else tones[static_cast<size_t>(j)] = 0;
    }
    return tones;
}

// ====================================================================================================================================
// JT9
// ====================================================================================================================================
namespace {
constexpr uint32_t kPoly1 = 0xF2D05351u;   // Layland-Lushbaugh polynomials of the K=32 r=1/2 code
constexpr uint32_t kPoly2 = 0xE4613C47u;

int Parity32(uint32_t v) {
    v ^= v >> 16;
    v ^= v >> 8;
    v ^= v >> 4;
    v ^= v >> 2;
    v ^= v >> 1;
    return static_cast<int>(v & 1u);
}

const std::array<int, 206>& InterleaveMap() {
    static const std::array<int, 206> j0 = [] {
        std::array<int, 206> m{};
        int k = -1;
        for (int i = 0; i < 256; ++i) {
            int n = 0;
            for (int bit = 0; bit < 8; ++bit) n = 2 * n + ((i >> bit) & 1);   // the 8-bit reversal of i
            if (n <= 205) m[static_cast<size_t>(++k)] = n;
        }
        return m;
    }();
    return j0;
}
} // namespace

const std::array<int, 85>& Jt9SyncVector() {
    static const std::array<int, 85> isync = {
        1, 1, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
        0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1};
    return isync;
}

std::array<uint8_t, 206> Jt9EncodeBits(const MessageWords& words) {
    // The 72 message bits (six per word, first bit first) and 31 zero tail bits.
    std::array<int, 103> in{};
    for (int w = 0; w < 12; ++w) {
        for (int b = 0; b < 6; ++b) in[static_cast<size_t>(w * 6 + b)] = (words[static_cast<size_t>(w)] >> (5 - b)) & 1;
    }
    std::array<uint8_t, 206> out{};
    uint32_t state = 0;
    int k = 0;
    for (int i = 0; i < 103; ++i) {
        state = (state << 1) | static_cast<uint32_t>(in[static_cast<size_t>(i)]);
        out[static_cast<size_t>(k++)] = static_cast<uint8_t>(Parity32(state & kPoly1));
        out[static_cast<size_t>(k++)] = static_cast<uint8_t>(Parity32(state & kPoly2));
    }
    return out;
}

void Jt9Interleave(std::array<uint8_t, 206>& bits) {
    const auto& j0 = InterleaveMap();
    std::array<uint8_t, 206> out{};
    for (size_t i = 0; i < 206; ++i) out[static_cast<size_t>(j0[i])] = bits[i];
    bits = out;
}

void Jt9Deinterleave(std::array<uint8_t, 206>& bits) {
    const auto& j0 = InterleaveMap();
    std::array<uint8_t, 206> out{};
    for (size_t i = 0; i < 206; ++i) out[i] = bits[static_cast<size_t>(j0[i])];
    bits = out;
}

std::array<int, 85> Jt9Tones(const MessageWords& words) {
    std::array<uint8_t, 206> bits = Jt9EncodeBits(words);
    Jt9Interleave(bits);
    std::array<int, 69> data{};   // three bits per symbol (the 207th bit is zero)
    for (int s = 0; s < 69; ++s) {
        int n = 0;
        for (int b = 0; b < 3; ++b) {
            const int idx = s * 3 + b;
            n = (n << 1) | (idx < 206 ? bits[static_cast<size_t>(idx)] : 0);
        }
        data[static_cast<size_t>(s)] = n ^ (n >> 1);   // Gray code
    }
    std::array<int, 85> tones{};
    const auto& isync = Jt9SyncVector();
    int j = 0;
    for (int i = 0; i < 85; ++i) {
        if (isync[static_cast<size_t>(i)] == 1) tones[static_cast<size_t>(i)] = 0;
        else tones[static_cast<size_t>(i)] = data[static_cast<size_t>(j++)] + 1;
    }
    return tones;
}

std::optional<Jt9Decoded> Jt9FanoDecode(const std::array<uint8_t, 206>& softBits, int maxCyclesPerBit) {
    static const std::array<int, 512> mettab = [] {
        static const double xx0[256] = {
#include "jt9_metric_table.inc"
        };
        std::array<int, 512> t{};
        const double scale = 50.0, bias = 0.5;
        const int ib = 160;
        const int slope = 2;
        auto idx = [](int soft, int bit) { return static_cast<size_t>((soft + 128) * 2 + bit); };
        for (int i = 0; i < 256; ++i) t[idx(i - 128, 0)] = static_cast<int>(std::lround(scale * (xx0[i] - bias)));
        for (int i = ib + 1; i < 256; ++i) t[idx(i - 128, 0)] = t[idx(ib - 128, 0)] - slope * (i - ib);
        for (int i = 1; i < 256; ++i) t[idx(128 - i, 1)] = t[idx(i - 128, 0)];
        t[idx(-128, 1)] = t[idx(-127, 1)];
        return t;
    }();
    const int nbits = 103;
    const int ntail = nbits - 31;
    const int ndelta = static_cast<int>(std::lround(3.4 * 50.0));
    auto mt = [&](int unsignedSoft, int bit) { return mettab[static_cast<size_t>(unsignedSoft * 2 + bit)]; };   // unsignedSoft - 128 + 128
    std::array<std::array<int, 103>, 4> metrics{};
    for (int np = 0; np < nbits; ++np) {
        const int a = softBits[static_cast<size_t>(2 * np)];
        const int b = softBits[static_cast<size_t>(2 * np + 1)];
        metrics[0][static_cast<size_t>(np)] = mt(a, 0) + mt(b, 0);
        metrics[1][static_cast<size_t>(np)] = mt(a, 0) + mt(b, 1);
        metrics[2][static_cast<size_t>(np)] = mt(a, 1) + mt(b, 0);
        metrics[3][static_cast<size_t>(np)] = mt(a, 1) + mt(b, 1);
    }
    std::array<uint32_t, 104> nstate{};
    std::array<int, 104> gamma{};
    std::array<std::array<int, 104>, 2> tm{};
    std::array<int, 104> ii{};
    auto branchSymbols = [&](uint32_t state) {
        int lsym = Parity32(state & kPoly1);
        lsym = lsym + lsym + Parity32(state & kPoly2);
        return lsym;
    };
    int np = 0;
    nstate[0] = 0;
    {
        const int lsym = branchSymbols(nstate[0]);
        const int m0 = metrics[static_cast<size_t>(lsym)][0];
        const int m1 = metrics[static_cast<size_t>(lsym ^ 3)][0];
        if (m0 > m1) {
            tm[0][0] = m0;
            tm[1][0] = m1;
        } else {
            tm[0][0] = m1;
            tm[1][0] = m0;
            nstate[0] += 1;
        }
    }
    ii[0] = 0;
    gamma[0] = 0;
    int nt = 0;
    const long long maxCycles = static_cast<long long>(nbits) * maxCyclesPerBit;
    long long i = 1;
    bool done = false;
    for (; i <= maxCycles; ++i) {
        const int ngamma = gamma[static_cast<size_t>(np)] + tm[static_cast<size_t>(ii[static_cast<size_t>(np)])][static_cast<size_t>(np)];
        if (ngamma >= nt) {
            if (gamma[static_cast<size_t>(np)] < nt + ndelta) nt += ndelta * ((ngamma - nt) / ndelta);
            gamma[static_cast<size_t>(np) + 1] = ngamma;
            nstate[static_cast<size_t>(np) + 1] = nstate[static_cast<size_t>(np)] << 1;
            ++np;
            if (np == nbits) {
                done = true;
                break;
            }
            const int lsym = branchSymbols(nstate[static_cast<size_t>(np)]);
            if (np >= ntail) {
                tm[0][static_cast<size_t>(np)] = metrics[static_cast<size_t>(lsym)][static_cast<size_t>(np)];
            } else {
                const int m0 = metrics[static_cast<size_t>(lsym)][static_cast<size_t>(np)];
                const int m1 = metrics[static_cast<size_t>(lsym ^ 3)][static_cast<size_t>(np)];
                if (m0 > m1) {
                    tm[0][static_cast<size_t>(np)] = m0;
                    tm[1][static_cast<size_t>(np)] = m1;
                } else {
                    tm[0][static_cast<size_t>(np)] = m1;
                    tm[1][static_cast<size_t>(np)] = m0;
                    nstate[static_cast<size_t>(np)] += 1;
                }
            }
            ii[static_cast<size_t>(np)] = 0;
        } else {
            while (true) {
                bool noback = false;
                if (np == 0) noback = true;
                if (np > 0 && gamma[static_cast<size_t>(np) - 1] < nt) noback = true;
                if (noback) {
                    nt -= ndelta;
                    if (ii[static_cast<size_t>(np)] != 0) {
                        ii[static_cast<size_t>(np)] = 0;
                        nstate[static_cast<size_t>(np)] ^= 1u;
                    }
                    break;
                }
                --np;
                if (np < ntail && ii[static_cast<size_t>(np)] != 1) {
                    ii[static_cast<size_t>(np)] += 1;
                    nstate[static_cast<size_t>(np)] ^= 1u;
                    break;
                }
            }
        }
    }
    if (!done) return std::nullopt;
    Jt9Decoded out;
    out.metric = gamma[static_cast<size_t>(np)];
    out.cycles = static_cast<int>(i);
    // The decoded bit at depth k is the low bit of the state at that depth (WSJT-X reads them eight at a time from np = 7, 15, ...).
    std::array<int, 72> bits{};
    for (int k = 0; k < 72; ++k) bits[static_cast<size_t>(k)] = static_cast<int>(nstate[static_cast<size_t>(k)] & 1u);
    for (int w = 0; w < 12; ++w) {
        int v = 0;
        for (int b = 0; b < 6; ++b) v = (v << 1) | bits[static_cast<size_t>(w * 6 + b)];
        out.words[static_cast<size_t>(w)] = static_cast<uint8_t>(v);
    }
    return out;
}

} // namespace hl2::jt
