#include "hl2/jt/jt_modem.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <random>

#include "hl2/ft8/ft8_fft.hpp"

namespace hl2::jt {

namespace {

using Cx = std::complex<double>;

// ---- audio synthesis ------------------------------------------------------------------------------------------------------------------
template <size_t N>
std::vector<float> Synthesize(const std::array<int, N>& tones, double frequencyHz, double spacingHz, double symbolSeconds, double sampleRateHz) {
    const size_t total = static_cast<size_t>(std::llround(symbolSeconds * static_cast<double>(N) * sampleRateHz));
    std::vector<float> out(total);
    double phase = 0.0;
    for (size_t n = 0; n < total; ++n) {
        const size_t symbol = std::min(N - 1, static_cast<size_t>(static_cast<double>(n) / (symbolSeconds * sampleRateHz)));
        const double f = frequencyHz + tones[symbol] * spacingHz;
        phase += 2.0 * std::numbers::pi * f / sampleRateHz;
        if (phase > 2.0 * std::numbers::pi) phase -= 2.0 * std::numbers::pi;
        out[n] = static_cast<float>(std::sin(phase));
    }
    return out;
}

// ---- DFT of a stretch of audio at one frequency (rectangular window, phase referenced to the window start) ----------------------------------
Cx Dft(const std::vector<float>& x, long start, int n, double frequencyHz) {
    Cx sum(0.0, 0.0);
    const double w = -2.0 * std::numbers::pi * frequencyHz / kJtSampleRate;
    const Cx step(std::cos(w), std::sin(w));
    Cx rot(1.0, 0.0);
    const long size = static_cast<long>(x.size());
    for (int k = 0; k < n; ++k) {
        const long idx = start + k;
        if (idx >= 0 && idx < size) sum += static_cast<double>(x[static_cast<size_t>(idx)]) * rot;
        rot *= step;
        if ((k & 1023) == 1023) rot /= std::abs(rot);   // keep the phasor on the unit circle
    }
    return sum;
}

double Energy(const std::vector<float>& x, long start, int n, double frequencyHz) { return std::norm(Dft(x, start, n, frequencyHz)); }

// ---- spectrogram -------------------------------------------------------------------------------------------------------------------------
struct Spectrogram {
    int frames = 0;
    int bins = 0;        // bins from firstBin upwards
    int firstBin = 0;
    double binHz = 0.0;
    int hop = 0;
    int window = 0;
    std::vector<float> power;   // frames * bins
    [[nodiscard]] float At(int frame, int bin) const { return power[static_cast<size_t>(frame) * static_cast<size_t>(bins) + static_cast<size_t>(bin)]; }
};

Spectrogram MakeSpectrogram(const std::vector<float>& x, int window, int hop, int nfft, double lowHz, double highHz) {
    Spectrogram s;
    s.window = window;
    s.hop = hop;
    s.binHz = kJtSampleRate / nfft;
    s.firstBin = std::max(0, static_cast<int>(lowHz / s.binHz));
    const int lastBin = std::min(nfft / 2 - 1, static_cast<int>(highHz / s.binHz) + 1);
    s.bins = lastBin - s.firstBin + 1;
    if (s.bins <= 0) { s.bins = 0; return s; }   // a search band outside the spectrum: no frames, so no decode (a negative count would wrap round)
    if (x.size() < static_cast<size_t>(window)) return s;
    s.frames = static_cast<int>((x.size() - static_cast<size_t>(window)) / static_cast<size_t>(hop)) + 1;
    s.power.assign(static_cast<size_t>(s.frames) * static_cast<size_t>(s.bins), 0.0f);
    std::vector<float> hann(static_cast<size_t>(window));
    for (int i = 0; i < window; ++i) hann[static_cast<size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * (i + 0.5) / window));
    std::vector<std::complex<float>> buf(static_cast<size_t>(nfft));
    for (int f = 0; f < s.frames; ++f) {
        const size_t base = static_cast<size_t>(f) * static_cast<size_t>(hop);
        for (int i = 0; i < window; ++i) buf[static_cast<size_t>(i)] = std::complex<float>(x[base + static_cast<size_t>(i)] * hann[static_cast<size_t>(i)], 0.0f);
        std::fill(buf.begin() + window, buf.end(), std::complex<float>(0.0f, 0.0f));
        hl2::ft8::Fft(buf);
        for (int b = 0; b < s.bins; ++b) s.power[static_cast<size_t>(f) * static_cast<size_t>(s.bins) + static_cast<size_t>(b)] = std::norm(buf[static_cast<size_t>(s.firstBin + b)]);
    }
    return s;
}

double MedianBinPower(const Spectrogram& s) {
    std::vector<float> means(static_cast<size_t>(s.bins), 0.0f);
    for (int b = 0; b < s.bins; ++b) {
        double sum = 0.0;
        for (int f = 0; f < s.frames; ++f) sum += s.At(f, b);
        means[static_cast<size_t>(b)] = static_cast<float>(sum / std::max(1, s.frames));
    }
    std::nth_element(means.begin(), means.begin() + means.size() / 2, means.end());
    return std::max(1e-12, static_cast<double>(means[means.size() / 2]));
}

struct Candidate {
    double score = 0.0;
    int bin = 0;            // spectrogram bin of the sync tone
    int startHop = 0;       // start of symbol 0, in hops
};

// Keeps the best candidates, one per neighbourhood (a strong signal makes ridges in both bin and start time).
std::vector<Candidate> BestCandidates(std::vector<Candidate> all, int maxCount, int binGuard, int hopGuard) {
    std::sort(all.begin(), all.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
    std::vector<Candidate> kept;
    for (const Candidate& c : all) {
        bool near = false;
        for (const Candidate& k : kept) {
            if (std::abs(k.bin - c.bin) <= binGuard && std::abs(k.startHop - c.startHop) <= hopGuard) { near = true; break; }
        }
        if (near) continue;
        kept.push_back(c);
        if (static_cast<int>(kept.size()) >= maxCount) break;
    }
    return kept;
}

// ---- JT9 ---------------------------------------------------------------------------------------------------------------------------------
double Jt9SyncEnergy(const std::vector<float>& x, double f0, long start) {
    const auto& sync = Jt9SyncVector();
    double sum = 0.0;
    for (int i = 0; i < 85; ++i) {
        if (sync[static_cast<size_t>(i)] == 1) sum += Energy(x, start + static_cast<long>(i) * kJt9SymbolSamples, kJt9SymbolSamples, f0);
    }
    return sum;
}

bool PlausibleMessage(const std::string& message) {
    if (message.empty()) return false;
    if (message.find("000AAA") != std::string::npos) return false;
    return true;
}

std::optional<JtDecode> TryJt9(const std::vector<float>& x, double f0, long start, const JtDecodeOptions& options) {
    const auto& sync = Jt9SyncVector();
    // Tone energies of every symbol: 9 tones at f0 + k * spacing.
    std::array<std::array<double, 9>, 85> e{};
    for (int i = 0; i < 85; ++i) {
        for (int k = 0; k < 9; ++k) e[static_cast<size_t>(i)][static_cast<size_t>(k)] = Energy(x, start + static_cast<long>(i) * kJt9SymbolSamples, kJt9SymbolSamples, f0 + k * kJt9ToneSpacingHz);
    }
    // The 69 data symbols' eight tones, normalised to the average of their non-maximum tones (the noise).
    std::array<std::array<double, 8>, 69> ss3{};
    int m = 0;
    for (int i = 0; i < 85; ++i) {
        if (sync[static_cast<size_t>(i)] == 1) continue;
        for (int k = 0; k < 8; ++k) ss3[static_cast<size_t>(m)][static_cast<size_t>(k)] = e[static_cast<size_t>(i)][static_cast<size_t>(k) + 1];
        ++m;
    }
    double others = 0.0, sig = 0.0;
    for (int j = 0; j < 69; ++j) {
        double smax = 0.0, sum = 0.0;
        for (int k = 0; k < 8; ++k) {
            smax = std::max(smax, ss3[static_cast<size_t>(j)][static_cast<size_t>(k)]);
            sum += ss3[static_cast<size_t>(j)][static_cast<size_t>(k)];
        }
        others += sum - smax;
        sig += smax;
    }
    const double ave = std::max(1e-30, others / (69.0 * 7.0));
    for (auto& row : ss3) {
        for (double& v : row) v /= ave;
    }
    std::array<uint8_t, 206> soft{};
    int k = 0;
    for (int j = 0; j < 69; ++j) {
        const auto& s = ss3[static_cast<size_t>(j)];
        for (int bit = 2; bit >= 0; --bit) {
            double r1 = 0.0, r0 = 0.0;
            if (bit == 2) {
                r1 = std::max({s[4], s[5], s[6], s[7]});
                r0 = std::max({s[0], s[1], s[2], s[3]});
            } else if (bit == 1) {
                r1 = std::max({s[2], s[3], s[4], s[5]});
                r0 = std::max({s[0], s[1], s[6], s[7]});
            } else {
                r1 = std::max({s[1], s[2], s[4], s[7]});
                r0 = std::max({s[0], s[3], s[5], s[6]});
            }
            if (k < 206) {
                const long v = std::lround(std::clamp(10.0 * (r1 - r0), -127.0, 127.0));   // clamped first: long is 32 bits on Windows and a very strong signal overflowed it
                soft[static_cast<size_t>(k)] = static_cast<uint8_t>(128 + v);
            }
            ++k;
        }
    }
    Jt9Deinterleave(soft);
    const auto decoded = Jt9FanoDecode(soft, options.fanoCyclesPerBit);
    if (!decoded) return std::nullopt;
    const std::string message = UnpackMessage(decoded->words);
    if (!PlausibleMessage(message)) return std::nullopt;
    {   // As for JT65: the decoded message's tones must really be there in the audio (about 1 + the tone's signal-to-noise ratio in units of the noise, 4 or more even
        // at the weakest signals this decoder reaches; a wrong decode finds about 1).
        const auto tones = Jt9Tones(decoded->words);
        double energy = 0.0;
        int j = 0;
        for (int i = 0; i < 85; ++i) {
            if (sync[static_cast<size_t>(i)] == 1) continue;
            energy += ss3[static_cast<size_t>(j++)][static_cast<size_t>(tones[static_cast<size_t>(i)] - 1)];
        }
        if (energy / 69.0 < 2.2) return std::nullopt;
        double syncAtTone0 = 0.0, dataAtTone0 = 0.0;
        for (int i = 0; i < 85; ++i) (sync[static_cast<size_t>(i)] == 1 ? syncAtTone0 : dataAtTone0) += e[static_cast<size_t>(i)][0];
        if (syncAtTone0 / 16.0 < 1.8 * dataAtTone0 / 69.0) return std::nullopt;   // the sync tone is there in the sync symbols and not in the data symbols
    }
    JtDecode out;
    out.mode = 9;
    out.frequencyHz = f0;
    out.dtSeconds = static_cast<double>(start) / kJtSampleRate - 1.0;
    const double ratio = (sig / 69.0) / ave;   // (signal + noise) / noise in one tone's bandwidth
    const double snr = 10.0 * std::log10(std::max(ratio - 1.0, 1e-3)) - 10.0 * std::log10(2500.0 / kJt9ToneSpacingHz);
    out.snrDb = static_cast<int>(std::lround(std::clamp(snr, -50.0, 40.0)));
    out.message = message;
    return out;
}

} // namespace

std::vector<float> GenerateJt9Audio(const std::array<int, 85>& tones, double frequencyHz, double sampleRateHz) {
    return Synthesize(tones, frequencyHz, kJt9ToneSpacingHz, kJt9SymbolSamples / kJtSampleRate, sampleRateHz);
}

std::vector<float> GenerateJt65Audio(const std::array<int, 126>& tones, double frequencyHz, double sampleRateHz, int toneMultiplier) {
    return Synthesize(tones, frequencyHz, kJt65ToneSpacingHz * toneMultiplier, kJt65SymbolSeconds, sampleRateHz);
}

std::vector<JtDecode> DecodeJt9Minute(const std::vector<float>& audio, const JtDecodeOptions& options) {
    std::vector<JtDecode> results;
    constexpr int kHop = kJt9SymbolSamples / 4;
    constexpr int kNfft = 16384;
    const Spectrogram sg = MakeSpectrogram(audio, kJt9SymbolSamples, kHop, kNfft, options.lowHz, options.highHz);
    if (sg.frames < 4 * 85) return results;
    const double noise = MedianBinPower(sg);
    const auto& sync = Jt9SyncVector();
    const int maxStartHop = std::min(sg.frames - 4 * 84 - 1, static_cast<int>(5.0 * kJtSampleRate / kHop));
    std::vector<Candidate> all;
    for (int b = 0; b < sg.bins; ++b) {
        for (int s0 = 0; s0 <= maxStartHop; ++s0) {
            double s = 0.0, d = 0.0;
            for (int i = 0; i < 85; ++i) {
                const float p = sg.At(s0 + 4 * i, b);
                if (sync[static_cast<size_t>(i)] == 1) s += p;
                else d += p;
            }
            const double score = (s / 16.0 - d / 69.0) / noise;
            if (score > 1.2) all.push_back({score, b, s0});
        }
    }
    const std::vector<Candidate> candidates = BestCandidates(std::move(all), options.maxCandidates, 14, 3);
    for (const Candidate& c : candidates) {
        double f0 = (sg.firstBin + c.bin) * sg.binHz;
        long start = static_cast<long>(c.startHop) * kHop;
        // Refine the start time at the coarse frequency, then the frequency, then both a little finer.
        auto bestTime = [&](double f, long centre, long range, long step) {
            long best = centre;
            double bestE = -1.0;
            for (long t = centre - range; t <= centre + range; t += step) {
                const double e = Jt9SyncEnergy(audio, f, t);
                if (e > bestE) { bestE = e; best = t; }
            }
            return best;
        };
        auto bestFreq = [&](double centre, double range, double step, long t) {
            double best = centre, bestE = -1.0;
            for (double f = centre - range; f <= centre + range + 1e-9; f += step) {
                const double e = Jt9SyncEnergy(audio, f, t);
                if (e > bestE) { bestE = e; best = f; }
            }
            return best;
        };
        start = bestTime(f0, start, kHop, 288);
        f0 = bestFreq(f0, 1.6, 0.2, start);
        start = bestTime(f0, start, 300, 96);
        f0 = bestFreq(f0, 0.3, 0.05, start);
        const auto decode = TryJt9(audio, f0, start, options);
        if (!decode) continue;
        bool duplicate = false;
        for (const JtDecode& r : results) duplicate = duplicate || (r.message == decode->message && std::abs(r.frequencyHz - decode->frequencyHz) < 5.0);
        if (!duplicate) results.push_back(*decode);
    }
    std::sort(results.begin(), results.end(), [](const JtDecode& a, const JtDecode& b) { return a.snrDb > b.snrDb; });
    return results;
}

// ---- JT65 ---------------------------------------------------------------------------------------------------------------------------------
namespace {

constexpr double kJt65SymbolSamplesD = kJt65SymbolSeconds * kJtSampleRate;   // 4458.1
constexpr int kJt65SymbolSamples = 4458;

long Jt65SymbolStart(long start, int i) { return start + static_cast<long>(std::llround(i * kJt65SymbolSamplesD)); }

double Jt65SyncEnergy(const std::vector<float>& x, double f0, long start) {
    const auto& sync = Jt65SyncVector();
    double sum = 0.0;
    for (int i = 0; i < 126; ++i) {
        if (sync[static_cast<size_t>(i)] == 1) sum += Energy(x, Jt65SymbolStart(start, i), kJt65SymbolSamples, f0);
    }
    return sum;
}

std::optional<JtDecode> TryJt65(const std::vector<float>& x, double f0, long start, int toneMultiplier) {
    const auto& sync = Jt65SyncVector();
    // Energies of the 64 possible data tones (tones 2..65) of the 63 data symbols.
    std::vector<std::array<double, 64>> e;
    e.reserve(63);
    double syncEnergy = 0.0, dataEnergyAtSync = 0.0;   // the energy at the sync tone, in the sync symbols and in the data symbols (where JT65 never sends it)
    for (int i = 0; i < 126; ++i) {
        const long s = Jt65SymbolStart(start, i);
        if (sync[static_cast<size_t>(i)] == 1) {
            syncEnergy += Energy(x, s, kJt65SymbolSamples, f0);
            continue;
        }
        dataEnergyAtSync += Energy(x, s, kJt65SymbolSamples, f0);
        std::array<double, 64> row{};
        for (int t = 0; t < 64; ++t) row[static_cast<size_t>(t)] = Energy(x, s, kJt65SymbolSamples, f0 + (t + 2) * kJt65ToneSpacingHz * toneMultiplier);
        e.push_back(row);
    }
    // Hard decisions, in the order they were sent (Gray coded, interleaved), and how sure each is.
    std::array<int, 63> hard{};
    std::array<int, 63> reliability{};
    double sumMax = 0.0, sumAll = 0.0;
    for (int j = 0; j < 63; ++j) {
        int best = 0;
        double top = 0.0, second = 0.0, total = 0.0;
        for (int t = 0; t < 64; ++t) {
            const double v = e[static_cast<size_t>(j)][static_cast<size_t>(t)];
            total += v;
            if (v > top) { second = top; top = v; best = t; }
            else if (v > second) second = v;
        }
        // inverse Gray code
        int v = best, n = 0;
        for (; v; v >>= 1) n ^= v;
        hard[static_cast<size_t>(j)] = n;
        reliability[static_cast<size_t>(j)] = static_cast<int>(std::lround(1000.0 * (top - second) / std::max(top, 1e-30)));
        sumMax += top;
        sumAll += total;
    }
    {   // A real transmission uses most of the 64 tones across its 63 symbols; a strong signal of another mode puts the loudest tone in the same few places every time.
        std::array<bool, 64> seen{};
        int distinct = 0;
        for (int v : hard) {
            if (!seen[static_cast<size_t>(v & 63)]) {
                seen[static_cast<size_t>(v & 63)] = true;
                ++distinct;
            }
        }
        if (distinct < 20) return std::nullopt;
    }
    Jt65Deinterleave(hard);
    Jt65Deinterleave(reliability);
    // The least reliable symbols are tried as erasures, more and more of them.
    std::array<int, 63> order{};
    for (int i = 0; i < 63; ++i) order[static_cast<size_t>(i)] = i;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return reliability[static_cast<size_t>(a)] < reliability[static_cast<size_t>(b)]; });
    // Many erasure sets: the n least reliable symbols for n = 0, 4, 8 ... 44, and for each n several variants in which some of those are swapped for other symbols
    // from the next few least reliable (the Franke-Taylor idea of trying randomly chosen erasure sets, here with a fixed seed so a decode is repeatable).
    std::mt19937 rng(static_cast<unsigned>(std::llround(f0 * 100.0)) ^ 0x9e3779b9u);
    for (int trial = 0; trial < 12 * 12; ++trial) {
        const int erased = 4 * (trial / 12);
        const int variant = trial % 12;
        std::vector<int> erasures(order.begin(), order.begin() + erased);
        if (variant > 0 && erased > 0) {
            const int swaps = std::min(erased, 1 + variant / 3);
            for (int s = 0; s < swaps; ++s) {
                const size_t replace = static_cast<size_t>(rng() % static_cast<unsigned>(erased));
                const size_t pick = static_cast<size_t>(erased) + static_cast<size_t>(rng() % 12u);
                if (pick < 63 && std::find(erasures.begin(), erasures.end(), order[pick]) == erasures.end()) erasures[replace] = order[pick];
            }
        }
        const auto decoded = Jt65ReedSolomonDecode(hard, erasures);
        if (!decoded) continue;
        const std::string message = UnpackMessage(decoded->words);
        if (!PlausibleMessage(message)) continue;
        // A Reed-Solomon decode with many erasures succeeds for almost any received word, so the codeword it found is checked against the audio: a real transmission
        // has energy at the codeword's tone in nearly every symbol (the average energy there, in units of the noise, is 1 + the tone's signal-to-noise ratio, about 5 at
        // the weakest signals this decoder reaches), a wrong codeword has it only where it happens to agree with the loudest tone (about 2).
        const double ave = std::max(1e-30, (sumAll - sumMax) / (63.0 * 63.0));
        std::array<int, 63> sent = Jt65ReedSolomonEncode(decoded->words);
        Jt65Interleave(sent);   // in the order the symbols are sent
        double codewordEnergy = 0.0;
        for (int j = 0; j < 63; ++j) {
            const int tone = sent[static_cast<size_t>(j)] ^ (sent[static_cast<size_t>(j)] >> 1);   // Gray coded
            codewordEnergy += e[static_cast<size_t>(j)][static_cast<size_t>(tone)];
        }
        if (codewordEnergy / (63.0 * ave) < 3.0) continue;
        if (syncEnergy / (63.0 * ave) < 2.5 || syncEnergy < 1.8 * dataEnergyAtSync) continue;   // the 63 sync symbols must carry the sync tone and the data symbols must not (a strong signal of another mode has energy everywhere)
        JtDecode out;
        out.mode = 65;
        out.frequencyHz = f0;
        out.dtSeconds = static_cast<double>(start) / kJtSampleRate - 1.0;
        const double ratio = (sumMax / 63.0) / ave;
        const double snr = 10.0 * std::log10(std::max(ratio - 1.0, 1e-3)) - 10.0 * std::log10(2500.0 / kJt65ToneSpacingHz);
        out.snrDb = static_cast<int>(std::lround(std::clamp(snr, -50.0, 40.0)));
        out.message = message;
        (void)syncEnergy;
        return out;
    }
    return std::nullopt;
}

} // namespace

std::vector<JtDecode> DecodeJt65Minute(const std::vector<float>& audio, const JtDecodeOptions& options) {
    std::vector<JtDecode> results;
    constexpr int kHop = 557;   // an eighth of a symbol
    constexpr int kNfft = 8192;
    const Spectrogram sg = MakeSpectrogram(audio, kJt65SymbolSamples, kHop, kNfft, options.lowHz, options.highHz);
    if (sg.frames < 8 * 126) return results;
    const double noise = MedianBinPower(sg);
    const auto& sync = Jt65SyncVector();
    std::array<int, 126> offset{};   // each symbol's frame offset from the start frame
    for (int i = 0; i < 126; ++i) offset[static_cast<size_t>(i)] = static_cast<int>(std::lround(i * kJt65SymbolSamplesD / kHop));
    const int maxStartHop = std::min(sg.frames - offset[125] - 1, static_cast<int>(5.0 * kJtSampleRate / kHop));
    std::vector<Candidate> all;
    for (int b = 0; b < sg.bins; ++b) {
        for (int s0 = 0; s0 <= maxStartHop; ++s0) {
            double s = 0.0, d = 0.0;
            for (int i = 0; i < 126; ++i) {
                const float p = sg.At(s0 + offset[static_cast<size_t>(i)], b);
                if (sync[static_cast<size_t>(i)] == 1) s += p;
                else d += p;
            }
            const double score = (s / 63.0 - d / 63.0) / noise;
            if (score > 0.8) all.push_back({score, b, s0});
        }
    }
    const std::vector<Candidate> candidates = BestCandidates(std::move(all), options.maxCandidates, 8, 8);
    for (const Candidate& c : candidates) {
        double f0 = (sg.firstBin + c.bin) * sg.binHz;
        long start = static_cast<long>(c.startHop) * kHop;
        auto bestTime = [&](double f, long centre, long range, long step) {
            long best = centre;
            double bestE = -1.0;
            for (long t = centre - range; t <= centre + range; t += step) {
                const double e = Jt65SyncEnergy(audio, f, t);
                if (e > bestE) { bestE = e; best = t; }
            }
            return best;
        };
        auto bestFreq = [&](double centre, double range, double step, long t) {
            double best = centre, bestE = -1.0;
            for (double f = centre - range; f <= centre + range + 1e-9; f += step) {
                const double e = Jt65SyncEnergy(audio, f, t);
                if (e > bestE) { bestE = e; best = f; }
            }
            return best;
        };
        start = bestTime(f0, start, 2 * kHop, 140);
        f0 = bestFreq(f0, 2.2, 0.3, start);
        start = bestTime(f0, start, 200, 50);
        f0 = bestFreq(f0, 0.4, 0.08, start);
        const auto decode = TryJt65(audio, f0, start, options.jt65ToneMultiplier);
        if (!decode) continue;
        bool duplicate = false;
        for (const JtDecode& r : results) duplicate = duplicate || (r.message == decode->message && std::abs(r.frequencyHz - decode->frequencyHz) < 8.0);
        if (!duplicate) results.push_back(*decode);
    }
    std::sort(results.begin(), results.end(), [](const JtDecode& a, const JtDecode& b) { return a.snrDb > b.snrDb; });
    return results;
}

} // namespace hl2::jt
