#include "hl2/wspr/wspr_decoder.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>

#include "hl2/wspr/wspr_fano.hpp"
#include "hl2/wspr/wspr_fec.hpp"
#include "hl2/wspr/wspr_fft.hpp"
#include "hl2/wspr/wspr_osd.hpp"
#include "hl2/wspr/wspr_symbols.hpp"

namespace hl2::wspr {

namespace {

constexpr int kRate = 375;                 // baseband sample rate, Hz
constexpr int kSymbolSamples = 256;        // one symbol (0.6827 s) at 375 Hz
constexpr int kPoints = 46080;             // length of the baseband (122.9 s)
constexpr int kDecimation = 32;            // 12000 / 375
constexpr double kSecondsPerSample = 1.0 / kRate;
constexpr float kToneSpacing = 375.0f / 256.0f; // 1.4648 Hz
constexpr float kBinSpacing = kToneSpacing / 2.0f;  // the 512-point spectrum's bin width
constexpr int kInputLimit = 114 * 12000;   // samples of the recording used (the transmission ends about 112.6 s in)
constexpr int kInputLimit15 = 8 * kInputLimit;   // WSPR-15: everything 8 times as long

// The 162-bit sync vector, as 0/1 (same as WsprSyncVector, in the form the correlation loops want).
std::array<int, 162> SyncBits() {
    std::array<int, 162> s{};
    const auto& v = WsprSyncVector();
    for (size_t i = 0; i < 162; ++i) s[i] = v[i] ? 1 : 0;
    return s;
}

struct Baseband {
    std::vector<float> i;
    std::vector<float> q;
    // 65536 long like the reference decoder: the spectrogram windows read a little past kPoints (zeros).
    Baseband() : i(65536, 0.0f), q(65536, 0.0f) {}
};

// Mix down by a rational fraction (step/period) of the 12 kHz sample rate, low-pass (Kaiser, 160 Hz passband edge, 60 dB beyond 210 Hz)
// and decimate by 32 to 375 Hz complex. A positive output frequency is an audio frequency above the mixing frequency.
std::vector<std::complex<float>> Stage375(std::span<const float> audio, long limit, int period, int step) {
    constexpr int kHalf = 512;
    constexpr int kTaps = 2 * kHalf + 1;
    static const std::vector<float> taps = [] {
        const double cutoff = 185.0 / 12000.0;   // halfway through the transition band
        const double beta = 5.65;
        auto bessel0 = [](double x) {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 40; ++k) {
                term *= (x / (2.0 * k)) * (x / (2.0 * k));
                sum += term;
            }
            return sum;
        };
        std::vector<float> h(kTaps);
        double total = 0.0;
        for (int n = 0; n < kTaps; ++n) {
            const double x = n - kHalf;
            const double sinc = x == 0.0 ? 2.0 * cutoff : std::sin(2.0 * std::numbers::pi * cutoff * x) / (std::numbers::pi * x);
            const double r = x / kHalf;
            const double window = bessel0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / bessel0(beta);
            h[static_cast<size_t>(n)] = static_cast<float>(sinc * window);
            total += h[static_cast<size_t>(n)];
        }
        for (auto& v : h) v = static_cast<float>(v / total);
        return h;
    }();
    // exp(-j * 2 pi * step / period * m) for m mod period: the mix-down oscillator, exact because the frequency is a whole fraction of 12 kHz.
    std::vector<std::complex<float>> mix(static_cast<size_t>(period));
    for (int k = 0; k < period; ++k) {
        const double a = -2.0 * std::numbers::pi * step * k / period;
        mix[static_cast<size_t>(k)] = {static_cast<float>(std::cos(a)), static_cast<float>(std::sin(a))};
    }

    const long total = std::min<long>(static_cast<long>(audio.size()), limit);
    std::vector<std::complex<float>> out;
    out.reserve(static_cast<size_t>(total / kDecimation + 1));
    for (long centre = 0; centre < total + kHalf; centre += kDecimation) {
        float re = 0.0f, im = 0.0f;
        for (int k = -kHalf; k <= kHalf; ++k) {
            const long idx = centre + k;
            if (idx < 0 || idx >= total) continue;
            const float x = audio[static_cast<size_t>(idx)] * taps[static_cast<size_t>(k + kHalf)];
            const auto& m = mix[static_cast<size_t>(idx % period)];
            re += x * m.real();
            im += x * m.imag();
        }
        out.emplace_back(re * 4.0f, im * 4.0f);
    }
    return out;
}

// 12 kHz real audio -> complex baseband for the search. WSPR-2: 375 Hz, centred on 1500 Hz. WSPR-15: the same signal slowed 8 times, so
// 46.875 Hz, centred on 1612.5 Hz (a second low-pass and decimate by 8 after the first stage). Either way a symbol is 256 samples long.
Baseband Downconvert(std::span<const float> audio, bool wspr15) {
    Baseband out;
    if (!wspr15) {
        const auto s = Stage375(audio, kInputLimit, 8, 1);
        for (size_t n = 0; n < s.size() && n < static_cast<size_t>(kPoints); ++n) {
            out.i[n] = s[n].real();
            out.q[n] = s[n].imag();
        }
        return out;
    }
    const auto s = Stage375(audio, kInputLimit15, 320, 43);   // 1612.5 Hz = 12000 * 43 / 320
    constexpr int kHalf = 128;
    constexpr int kTaps = 2 * kHalf + 1;
    static const std::vector<float> taps = [] {
        const double cutoff = 23.4 / 375.0;   // just under the new Nyquist rate; everything of interest is inside 19 Hz
        const double beta = 5.65;
        auto bessel0 = [](double x) {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 40; ++k) {
                term *= (x / (2.0 * k)) * (x / (2.0 * k));
                sum += term;
            }
            return sum;
        };
        std::vector<float> h(kTaps);
        double total = 0.0;
        for (int n = 0; n < kTaps; ++n) {
            const double x = n - kHalf;
            const double sinc = x == 0.0 ? 2.0 * cutoff : std::sin(2.0 * std::numbers::pi * cutoff * x) / (std::numbers::pi * x);
            const double r = x / kHalf;
            const double window = bessel0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / bessel0(beta);
            h[static_cast<size_t>(n)] = static_cast<float>(sinc * window);
            total += h[static_cast<size_t>(n)];
        }
        for (auto& v : h) v = static_cast<float>(v / total);
        return h;
    }();
    for (int n = 0; n < kPoints; ++n) {
        const long centre = static_cast<long>(n) * 8;
        if (centre >= static_cast<long>(s.size())) break;
        float re = 0.0f, im = 0.0f;
        for (int k = -kHalf; k <= kHalf; ++k) {
            const long idx = centre + k;
            if (idx < 0 || idx >= static_cast<long>(s.size())) continue;
            re += s[static_cast<size_t>(idx)].real() * taps[static_cast<size_t>(k + kHalf)];
            im += s[static_cast<size_t>(idx)].imag() * taps[static_cast<size_t>(k + kHalf)];
        }
        out.i[static_cast<size_t>(n)] = re;
        out.q[static_cast<size_t>(n)] = im;
    }
    return out;
}

struct Candidate {
    float freq = 0.0f;   // Hz from 1500
    float snr = 0.0f;
    int shift = 0;       // samples from the start of the recording to the start of the first symbol
    float drift = 0.0f;
    float sync = 0.0f;
};

// Sets the four tone oscillators (relative to the centre frequency f): tables of cos and sin over one symbol.
struct Oscillators {
    float c[4][kSymbolSamples + 1];
    float s[4][kSymbolSamples + 1];
    void Set(float f) {
        for (int t = 0; t < 4; ++t) {
            const float dphi = static_cast<float>(2.0 * std::numbers::pi * kSecondsPerSample * (f + (t - 1.5f) * kToneSpacing));
            const float cd = std::cos(dphi), sd = std::sin(dphi);
            c[t][0] = 1.0f;
            s[t][0] = 0.0f;
            for (int j = 1; j <= kSymbolSamples; ++j) {
                c[t][j] = c[t][j - 1] * cd - s[t][j - 1] * sd;
                s[t][j] = c[t][j - 1] * sd + s[t][j - 1] * cd;
            }
        }
    }
};

// The searches of wsprd's sync_and_demodulate: mode 0 searches time lag only, mode 1 frequency only. Returns the best sync value
// (sum over symbols of the sync-pattern-weighted tone-pair power difference, divided by total power).
void SyncAndFind(const Baseband& bb, const std::array<int, 162>& pr3, float& f1, int ifmin, int ifmax, float fstep, int& shift1, int lagmin,
                 int lagmax, int lagstep, float drift1, float& syncOut, int mode) {
    float f0 = f1;
    if (mode == 0) { ifmin = 0; ifmax = 0; fstep = 0.0f; }
    if (mode == 1) { lagmin = shift1; lagmax = shift1; }

    Oscillators osc;
    float fplast = -10000.0f;
    float syncmax = -1e30f;
    int bestShift = shift1;
    float bestFreq = f1;
    const float f1Start = f1;

    for (int ifreq = ifmin; ifreq <= ifmax; ++ifreq) {
        f0 = f1Start + ifreq * fstep;
        for (int lag = lagmin; lag <= lagmax; lag += lagstep) {
            float ss = 0.0f, totp = 0.0f;
            for (int i = 0; i < 162; ++i) {
                const float fp = f0 + (drift1 / 2.0f) * (static_cast<float>(i) - 81.0f) / 81.0f;
                if (i == 0 || fp != fplast) {
                    osc.Set(fp);
                    fplast = fp;
                }
                float re[4] = {0, 0, 0, 0}, im[4] = {0, 0, 0, 0};
                for (int j = 0; j < kSymbolSamples; ++j) {
                    const int k = lag + i * kSymbolSamples + j;
                    if (k > 0 && k < kPoints) {
                        const float id = bb.i[static_cast<size_t>(k)], qd = bb.q[static_cast<size_t>(k)];
                        for (int t = 0; t < 4; ++t) {
                            re[t] += id * osc.c[t][j] + qd * osc.s[t][j];
                            im[t] += -id * osc.s[t][j] + qd * osc.c[t][j];
                        }
                    }
                }
                float p[4];
                for (int t = 0; t < 4; ++t) p[t] = std::sqrt(re[t] * re[t] + im[t] * im[t]);
                totp += p[0] + p[1] + p[2] + p[3];
                const float cmet = (p[1] + p[3]) - (p[0] + p[2]);
                ss = pr3[static_cast<size_t>(i)] == 1 ? ss + cmet : ss - cmet;
            }
            ss /= totp;
            if (ss > syncmax) {
                syncmax = ss;
                bestShift = lag;
                bestFreq = f0;
            }
        }
    }
    syncOut = syncmax;
    shift1 = bestShift;
    f1 = bestFreq;
}

// Soft symbols by non-coherent sequence detection over blocks of `nblock` symbols (1, 2 or 3); `bitByBit` normalises each bit decision
// by the larger of the two competing block powers. Output is 162 values 0..255 (128 = no information), not yet de-interleaved.
void SoftSymbols(const Baseband& bb, const std::array<int, 162>& pr3, float f0, int lag, float drift1, int symfac, int nblock, bool bitByBit,
                 std::array<uint8_t, 162>& symbols) {
    const int nseq = 1 << nblock;
    float is[4][162], qs[4][162], cf[4][162], sf[4][162];
    Oscillators osc;
    float fplast = -10000.0f;
    for (int i = 0; i < 162; ++i) {
        const float fp = f0 + (drift1 / 2.0f) * (static_cast<float>(i) - 81.0f) / 81.0f;
        if (i == 0 || fp != fplast) {
            osc.Set(fp);
            fplast = fp;
        }
        for (int t = 0; t < 4; ++t) {
            cf[t][i] = osc.c[t][kSymbolSamples];
            sf[t][i] = osc.s[t][kSymbolSamples];
            is[t][i] = 0.0f;
            qs[t][i] = 0.0f;
        }
        for (int j = 0; j < kSymbolSamples; ++j) {
            const int k = lag + i * kSymbolSamples + j;
            if (k > 0 && k < kPoints) {
                const float id = bb.i[static_cast<size_t>(k)], qd = bb.q[static_cast<size_t>(k)];
                for (int t = 0; t < 4; ++t) {
                    is[t][i] += id * osc.c[t][j] + qd * osc.s[t][j];
                    qs[t][i] += -id * osc.s[t][j] + qd * osc.c[t][j];
                }
            }
        }
    }

    float fsymb[162];
    for (int i = 0; i < 162; i += nblock) {
        float p[512];
        for (int j = 0; j < nseq; ++j) {
            float xi = 0.0f, xq = 0.0f, cm = 1.0f, sm = 0.0f;
            for (int ib = 0; ib < nblock; ++ib) {
                const int b = (j >> (nblock - 1 - ib)) & 1;
                const int itone = pr3[static_cast<size_t>(i + ib)] + 2 * b;
                xi += is[itone][i + ib] * cm + qs[itone][i + ib] * sm;
                xq += qs[itone][i + ib] * cm - is[itone][i + ib] * sm;
                const float cmp = cf[itone][i + ib] * cm - sf[itone][i + ib] * sm;
                const float smp = sf[itone][i + ib] * cm + cf[itone][i + ib] * sm;
                cm = cmp;
                sm = smp;
            }
            p[j] = std::sqrt(xi * xi + xq * xq);
        }
        for (int ib = 0; ib < nblock; ++ib) {
            const int imask = 1 << (nblock - 1 - ib);
            float xm1 = 0.0f, xm0 = 0.0f;
            for (int j = 0; j < nseq; ++j) {
                if (j & imask) xm1 = std::max(xm1, p[j]); else xm0 = std::max(xm0, p[j]);
            }
            fsymb[i + ib] = xm1 - xm0;
            if (bitByBit) fsymb[i + ib] /= (xm1 > xm0 ? xm1 : xm0);
        }
    }
    float fsum = 0.0f, f2sum = 0.0f;
    for (int i = 0; i < 162; ++i) {
        fsum += fsymb[i] / 162.0f;
        f2sum += fsymb[i] * fsymb[i] / 162.0f;
    }
    const float fac = std::sqrt(std::max(1e-30f, f2sum - fsum * fsum));
    for (int i = 0; i < 162; ++i) {
        float v = static_cast<float>(symfac) * fsymb[i] / fac;
        v = std::clamp(v, -128.0f, 127.0f);
        symbols[static_cast<size_t>(i)] = static_cast<uint8_t>(v + 128.0f);
    }
}

// Removes a decoded signal from the baseband: build its reference waveform (known tones, linear drift), find its complex amplitude
// by low-pass filtering the data times the conjugate reference, and subtract amplitude times reference.
void SubtractSignal(Baseband& bb, float f0, int shift0, float drift0, const std::array<uint8_t, 162>& tones) {
    constexpr int nsym = 162, nspersym = kSymbolSamples, nfilt = 360;
    constexpr int nsig = nsym * nspersym;
    constexpr int nc2 = 45000;
    std::vector<float> refi(nc2, 0.0f), refq(nc2, 0.0f), ci(nc2, 0.0f), cq(nc2, 0.0f), cfi(nc2, 0.0f), cfq(nc2, 0.0f);

    const float twopidt = static_cast<float>(2.0 * std::numbers::pi * kSecondsPerSample);
    float phi = 0.0f;
    for (int i = 0; i < nsym; ++i) {
        const float cs = static_cast<float>(tones[static_cast<size_t>(i)]);
        const float dphi = twopidt * (f0 + (drift0 / 2.0f) * (static_cast<float>(i) - nsym / 2.0f) / (nsym / 2.0f) + (cs - 1.5f) * kToneSpacing);
        for (int j = 0; j < nspersym; ++j) {
            const int ii = nspersym * i + j;
            refi[static_cast<size_t>(ii)] = std::cos(phi);
            refq[static_cast<size_t>(ii)] = std::sin(phi);
            phi += dphi;
        }
    }

    float w[nfilt], partialsum[nfilt];
    float norm = 0.0f;
    for (int i = 0; i < nfilt; ++i) {
        w[i] = std::sin(static_cast<float>(std::numbers::pi) * static_cast<float>(i) / static_cast<float>(nfilt - 1));
        norm += w[i];
        partialsum[i] = 0.0f;
    }
    for (int i = 0; i < nfilt; ++i) w[i] /= norm;
    for (int i = 1; i < nfilt; ++i) partialsum[i] = partialsum[i - 1] + w[i];

    for (int i = 0; i < nsig; ++i) {
        const int k = shift0 + i;
        if (k > 0 && k < kPoints) {
            ci[static_cast<size_t>(i + nfilt)] = bb.i[static_cast<size_t>(k)] * refi[static_cast<size_t>(i)] + bb.q[static_cast<size_t>(k)] * refq[static_cast<size_t>(i)];
            cq[static_cast<size_t>(i + nfilt)] = bb.q[static_cast<size_t>(k)] * refi[static_cast<size_t>(i)] - bb.i[static_cast<size_t>(k)] * refq[static_cast<size_t>(i)];
        }
    }
    for (int i = nfilt / 2; i < nc2 - nfilt / 2; ++i) {
        float a = 0.0f, b = 0.0f;
        for (int j = 0; j < nfilt; ++j) {
            a += w[j] * ci[static_cast<size_t>(i - nfilt / 2 + j)];
            b += w[j] * cq[static_cast<size_t>(i - nfilt / 2 + j)];
        }
        cfi[static_cast<size_t>(i)] = a;
        cfq[static_cast<size_t>(i)] = b;
    }
    for (int i = 0; i < nsig; ++i) {
        float n;
        if (i < nfilt / 2) n = partialsum[nfilt / 2 + i];
        else if (i > nsig - 1 - nfilt / 2) n = partialsum[nfilt / 2 + nsig - 1 - i];
        else n = 1.0f;
        const int k = shift0 + i;
        const int j = i + nfilt;
        if (k > 0 && k < kPoints) {
            bb.i[static_cast<size_t>(k)] -= (cfi[static_cast<size_t>(j)] * refi[static_cast<size_t>(i)] - cfq[static_cast<size_t>(j)] * refq[static_cast<size_t>(i)]) / n;
            bb.q[static_cast<size_t>(k)] -= (cfi[static_cast<size_t>(j)] * refq[static_cast<size_t>(i)] + cfq[static_cast<size_t>(j)] * refi[static_cast<size_t>(i)]) / n;
        }
    }
}

// The 162 channel tones for 81 decoded message bits (re-encoded the way the transmitter does).
std::array<uint8_t, 162> TonesForBits(const std::array<bool, 81>& bits) {
    return CombineWithSync(BitReverseInterleave(ConvolutionalEncode(bits)));
}

} // namespace

std::vector<WsprSlotDecode> DecodeWsprSlot(std::span<const float> audio, WsprHashTable& hashes, const WsprDecoderOptions& options) {
    std::vector<WsprSlotDecode> results;
    const size_t minSamples = static_cast<size_t>(60 * 12000) * (options.wspr15 ? 8u : 1u);
    if (audio.size() < minSamples) return results; // not enough of a recording to hold a whole transmission

    const std::array<int, 162> pr3 = SyncBits();
    Baseband bb = Downconvert(audio, options.wspr15);

    constexpr int symfac = 50;
    const float minrms = 52.0f * (symfac / 64.0f);
    constexpr int delta = 60;
    constexpr int iifac = 8;
    constexpr int nffts = 4 * (kPoints / 512) - 1;

    // Spectral analysis window (two symbols, half-sine shaped).
    std::array<float, 512> window{};
    for (int j = 0; j < 512; ++j) window[static_cast<size_t>(j)] = std::sin(0.006147931f * static_cast<float>(j));

    struct Found { std::string call; float freq; };
    std::vector<Found> found;
    int decodesInPass = 0;

    for (int ipass = 0; ipass < std::max(1, options.passes); ++ipass) {
        if (ipass == 1 && decodesInPass == 0 && options.passes > 2) ipass = 2;
        int nblocksize;
        int maxdrift;
        float minsync2;
        if (ipass < 2) {
            nblocksize = 1;
            maxdrift = 4;
            minsync2 = 0.12f;
        } else {
            nblocksize = 4; // block lengths 1, 2, 3 then bit-by-bit
            maxdrift = 0;
            minsync2 = 0.10f;
        }
        decodesInPass = 0;

        // Spectrogram: 512-point transforms over two symbols, stepped by half a symbol. ps[bin][time], DC at bin 256.
        std::vector<float> ps(static_cast<size_t>(512) * nffts);
        {
            std::vector<std::complex<float>> buf(512);
            for (int t = 0; t < nffts; ++t) {
                for (int j = 0; j < 512; ++j) {
                    const int k = t * 128 + j;
                    buf[static_cast<size_t>(j)] = {bb.i[static_cast<size_t>(k)] * window[static_cast<size_t>(j)], bb.q[static_cast<size_t>(k)] * window[static_cast<size_t>(j)]};
                }
                Fft(buf);
                for (int j = 0; j < 512; ++j) {
                    int k = j + 256;
                    if (k > 511) k -= 512;
                    ps[static_cast<size_t>(j) * nffts + static_cast<size_t>(t)] = std::norm(buf[static_cast<size_t>(k)]);
                }
            }
        }
        auto P = [&](int bin, int t) { return ps[static_cast<size_t>(bin) * nffts + static_cast<size_t>(t)]; };

        // Average spectrum, smoothed with a 7-point window over +-150 Hz; the noise level is its 30th percentile.
        std::array<float, 512> psavg{};
        for (int j = 0; j < 512; ++j) {
            float sum = 0.0f;
            for (int t = 0; t < nffts; ++t) sum += P(j, t);
            psavg[static_cast<size_t>(j)] = sum;
        }
        std::array<float, 411> smspec{};
        for (int i = 0; i < 411; ++i) {
            float sum = 0.0f;
            for (int j = -3; j <= 3; ++j) sum += psavg[static_cast<size_t>(256 - 205 + i + j)];
            smspec[static_cast<size_t>(i)] = sum;
        }
        std::array<float, 411> sorted = smspec;
        std::sort(sorted.begin(), sorted.end());
        const float noiseLevel = std::max(sorted[122], 1e-30f);

        // Renormalise so that peaks read as an SNR estimate (threshold SNR is about -33 dB in 2500 Hz).
        const float minSnr = std::pow(10.0f, -8.0f / 10.0f);
        const float snrScaling = options.wspr15 ? 35.3f : 26.3f;
        for (auto& v : smspec) {
            v = v / noiseLevel - 1.0f;
            if (v < minSnr) v = 0.1f * minSnr;
        }

        std::vector<Candidate> candidates;
        for (int j = 1; j < 410; ++j) {
            if (smspec[static_cast<size_t>(j)] > smspec[static_cast<size_t>(j - 1)] && smspec[static_cast<size_t>(j)] > smspec[static_cast<size_t>(j + 1)] && candidates.size() < 200) {
                Candidate c;
                c.freq = static_cast<float>(j - 205) * kBinSpacing;
                c.snr = 10.0f * std::log10(smspec[static_cast<size_t>(j)]) - snrScaling;
                candidates.push_back(c);
            }
        }
        if (options.deepSearch) {
            for (int j = 0; j < 411; j += 3) {
                if (smspec[static_cast<size_t>(j)] > minSnr && candidates.size() < 200) {
                    Candidate c;
                    c.freq = static_cast<float>(j - 205) * kBinSpacing;
                    c.snr = 10.0f * std::log10(smspec[static_cast<size_t>(j)]) - snrScaling;
                    candidates.push_back(c);
                }
            }
        }
        candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
                                        [&](const Candidate& c) {
                                            const double realOffset = options.wspr15 ? c.freq / 8.0 : c.freq;   // the window is in real Hz
                                            return realOffset < options.minOffsetHz || realOffset > options.maxOffsetHz;
                                        }),
                         candidates.end());
        std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.snr > b.snr; });
        if (candidates.size() > options.maxCandidates) candidates.resize(options.maxCandidates);

        // Coarse estimates of time offset, frequency and drift for each candidate, from the spectrogram.
        for (auto& cand : candidates) {
            float smax = -1e30f;
            const int if0 = static_cast<int>(cand.freq / kBinSpacing + 256.0f);
            for (int ifr = if0 - 2; ifr <= if0 + 2; ++ifr) {
                for (int k0 = -10; k0 < 22; ++k0) {
                    for (int idrift = -maxdrift; idrift <= maxdrift; ++idrift) {
                        float ss = 0.0f, pow = 0.0f;
                        for (int k = 0; k < 162; ++k) {
                            const int ifd = static_cast<int>(static_cast<float>(ifr) + (static_cast<float>(k) - 81.0f) / 81.0f * static_cast<float>(idrift) / (2.0f * kBinSpacing));
                            const int kindex = k0 + 2 * k;
                            if (kindex >= 0 && kindex < nffts && ifd - 3 >= 0 && ifd + 3 < 512) {
                                const float p0 = std::sqrt(P(ifd - 3, kindex)), p1 = std::sqrt(P(ifd - 1, kindex));
                                const float p2 = std::sqrt(P(ifd + 1, kindex)), p3 = std::sqrt(P(ifd + 3, kindex));
                                ss += static_cast<float>(2 * pr3[static_cast<size_t>(k)] - 1) * ((p1 + p3) - (p0 + p2));
                                pow += p0 + p1 + p2 + p3;
                            }
                        }
                        const float sync1 = pow > 0.0f ? ss / pow : -1.0f;
                        if (sync1 > smax) {
                            smax = sync1;
                            cand.shift = 128 * (k0 + 1);
                            cand.drift = static_cast<float>(idrift);
                            cand.freq = static_cast<float>(ifr - 256) * kBinSpacing;
                            cand.sync = sync1;
                        }
                    }
                }
            }
        }

        // Refine each candidate's frequency, time offset and drift directly against the baseband.
        for (auto& cand : candidates) {
            float f1 = cand.freq, drift1 = cand.drift, sync1 = cand.sync;
            int shift1 = cand.shift;
            int lagmin = shift1 - 128, lagmax = shift1 + 128;
            const int lagstep = 64;
            SyncAndFind(bb, pr3, f1, 0, 0, 0.0f, shift1, lagmin, lagmax, lagstep, drift1, sync1, 0);
            SyncAndFind(bb, pr3, f1, -2, 2, 0.25f, shift1, lagmin, lagmax, lagstep, drift1, sync1, 1);
            if (ipass < 2) {
                float syncp = 0.0f, syncm = 0.0f;
                float driftp = drift1 + 0.5f, driftm = drift1 - 0.5f;
                float fp = f1, fm = f1;
                int sp = shift1, sm = shift1;
                SyncAndFind(bb, pr3, fp, 0, 0, 0.0f, sp, lagmin, lagmax, lagstep, driftp, syncp, 1);
                SyncAndFind(bb, pr3, fm, 0, 0, 0.0f, sm, lagmin, lagmax, lagstep, driftm, syncm, 1);
                if (syncp > sync1) { drift1 = driftp; sync1 = syncp; }
                else if (syncm > sync1) { drift1 = driftm; sync1 = syncm; }
            }
            if (sync1 > 0.10f) {
                lagmin = shift1 - 32;
                lagmax = shift1 + 32;
                SyncAndFind(bb, pr3, f1, 0, 0, 0.0f, shift1, lagmin, lagmax, 16, drift1, sync1, 0);
                SyncAndFind(bb, pr3, f1, -2, 2, 0.05f, shift1, lagmin, lagmax, 16, drift1, sync1, 1);
                cand.freq = f1;
                cand.shift = shift1;
                cand.drift = drift1;
                cand.sync = sync1;
            }
        }

        // Merge candidates that landed on the same signal, and drop the ones with weak sync.
        std::vector<Candidate> distinct;
        for (const auto& cand : candidates) {
            bool dupe = false;
            for (auto& d : distinct) {
                if (std::fabs(cand.freq - d.freq) < 0.05f && std::abs(cand.shift - d.shift) < 16) {
                    if (cand.sync > d.sync) d = cand;
                    dupe = true;
                    break;
                }
            }
            if (!dupe && cand.sync > minsync2) distinct.push_back(cand);
        }

        // Decode each distinct candidate.
        for (auto& cand : distinct) {
            const float f1 = cand.freq;
            const int shift1 = cand.shift;
            const float drift1 = cand.drift;
            bool notDecoded = true;
            std::array<bool, 81> decodedBits{};
            int usedShift = shift1;
            unsigned cycles = 0;
            bool viaDeepDecode = false;

            for (int ib = 1; ib <= nblocksize && notDecoded; ++ib) {
                int blocksize = ib;
                bool bitmetric = false;
                if (ib == 4) { blocksize = 1; bitmetric = true; }
                for (int idt = 0; notDecoded && idt <= 128 / iifac; ++idt) {
                    int ii = (idt + 1) / 2;
                    if (idt % 2 == 1) ii = -ii;
                    ii *= iifac;
                    const int jittered = shift1 + ii;

                    std::array<uint8_t, 162> symbols{};
                    SoftSymbols(bb, pr3, f1, jittered, drift1, symfac, blocksize, bitmetric, symbols);
                    float sq = 0.0f;
                    for (int i = 0; i < 162; ++i) {
                        const float y = static_cast<float>(symbols[static_cast<size_t>(i)]) - 128.0f;
                        sq += y * y;
                    }
                    const float rms = std::sqrt(sq / 162.0f);
                    if (rms > minrms) {
                        DeinterleaveSymbols(symbols);
                        const FanoResult fano = FanoDecode(symbols, options.maxCyclesPerBit, delta);
                        cycles = fano.cycles;
                        if (fano.success) {
                            notDecoded = false;
                            decodedBits = fano.bits;
                            usedShift = jittered;
                        } else if (options.osdDepth >= 0 && idt == 0) {
                            // Deep decode: the best codeword the ordered-statistics search can find, kept only when it names a
                            // call (and locator) already heard - without that check it would too often "decode" noise.
                            const OsdResult osd = OsdDecode(symbols, options.osdDepth);
                            std::array<uint8_t, 162> hard{};
                            for (size_t i = 0; i < 162; ++i) hard[i] = osd.codeword[i] ? 255 : 0;
                            const FanoResult again = FanoDecode(hard, options.maxCyclesPerBit, delta);
                            if (again.success) {
                                std::array<bool, 50> osdPayload{};
                                for (size_t i = 0; i < 50; ++i) osdPayload[i] = again.bits[i];
                                const auto osdMessage = UnpackWsprAnyMessage(osdPayload, nullptr);
                                if (osdMessage && osdMessage->plausible) {
                                    const auto& m = osdMessage->message;
                                    const bool known = (m.type == 1 && IsValidWsprPower(m.powerDbm) && hashes.Knows(m.callsign, m.locator)) ||
                                                       (m.type == 2 && hashes.Knows(m.callsign));
                                    if (known) {
                                        notDecoded = false;
                                        decodedBits = again.bits;
                                        usedShift = jittered;
                                        viaDeepDecode = true;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            if (notDecoded) continue;
            ++decodesInPass;

            std::array<bool, 50> payload{};
            for (size_t i = 0; i < 50; ++i) payload[i] = decodedBits[i];
            const auto unpacked = UnpackWsprAnyMessage(payload, &hashes);
            const bool printable = unpacked && unpacked->plausible && !(unpacked->message.type == 1 && !IsValidWsprPower(unpacked->message.powerDbm));
            if (!printable) continue;

            // Take the signal out so weaker ones near it can be found on the next pass.
            SubtractSignal(bb, f1, usedShift, drift1, TonesForBits(decodedBits));

            // Same call within 4 Hz is a duplicate decode of the one already listed.
            bool dupe = false;
            for (const auto& f : found) {
                if (f.call == unpacked->message.callsign && std::fabs(f1 - f.freq) < 4.0f) dupe = true;
            }
            if (dupe) continue;
            found.push_back({unpacked->message.callsign, f1});

            WsprSlotDecode d;
            d.message = unpacked->message;
            if (options.wspr15) {
                d.centerHz = kWspr15CentreHz + f1 / 8.0;
                d.dtSeconds = usedShift * 8.0 * kSecondsPerSample - 1.0;
            } else {
                d.centerHz = 1500.0 + f1;
                d.dtSeconds = usedShift * kSecondsPerSample - 1.0;
            }
            d.deepDecode = viaDeepDecode;
            d.snrDb = cand.snr;
            d.driftHz = options.wspr15 ? drift1 / 8.0 : drift1;
            d.sync = cand.sync;
            d.cycles = cycles;
            results.push_back(d);
        }
    }

    std::sort(results.begin(), results.end(), [](const WsprSlotDecode& a, const WsprSlotDecode& b) { return a.centerHz < b.centerHz; });
    return results;
}

} // namespace hl2::wspr
