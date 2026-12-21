#include "hl2/ft8/ft8_multi.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
#include <string>
#include <unordered_map>

#include "hl2/ft8/ft4_modulator.hpp"
#include "hl2/ft8/ft4_rx.hpp"
#include "hl2/ft8/ft4_whitening.hpp"
#include "hl2/ft8/ft8_crc.hpp"
#include "hl2/ft8/ft8_fft.hpp"
#include "hl2/ft8/ft8_ldpc.hpp"
#include "hl2/ft8/ft8_modulator.hpp"
#include "hl2/ft8/ft8_rx.hpp"
#include "hl2/ft8/ft4_symbols.hpp"
#include "hl2/ft8/ft8_symbols.hpp"

namespace hl2::ft8 {

namespace {

struct SyncSymbol {
    int framePosition;
    int tone;
};

// The sync (Costas) symbols of each mode: required protocol constants, as in ft8_rx.cpp and ft4_rx.cpp.
std::vector<SyncSymbol> Ft8SyncSymbols() {
    constexpr std::array<int, 7> costas = {3, 1, 4, 0, 6, 5, 2};
    std::vector<SyncSymbol> out;
    for (int start : {0, 36, 72})
        for (int i = 0; i < 7; ++i) out.push_back({start + i, costas[static_cast<size_t>(i)]});
    return out;
}

std::vector<SyncSymbol> Ft4SyncSymbols() {
    constexpr std::array<std::array<int, 4>, 4> costas = {{{0, 1, 3, 2}, {1, 0, 2, 3}, {2, 3, 1, 0}, {3, 2, 0, 1}}};
    constexpr std::array<int, 4> starts = {1, 34, 67, 100};
    std::vector<SyncSymbol> out;
    for (size_t b = 0; b < 4; ++b)
        for (int i = 0; i < 4; ++i) out.push_back({starts[b] + i, costas[b][static_cast<size_t>(i)]});
    return out;
}

struct Mode {
    std::vector<SyncSymbol> sync;
    double symbolSeconds;
    double toneSpacingHz;
    int tones;
};

// Scores every (frequency, start time) by how much stronger the sync tones are than the other tones in the same symbols. A
// ratio, not a sum, so a loud station does not push the quiet ones off the list. Returns the best start time of each frequency
// that stands out from its neighbours, best first.
std::vector<SyncCandidate> FindCandidates(const std::vector<float>& audio, float sampleRateHz, const Mode& mode,
                                          const MultiDecodeOptions& o) {
    std::vector<SyncCandidate> found;
    if (o.freqStepHz <= 0.0 || o.timeStepSeconds <= 0.0 || o.freqMaxHz < o.freqMinHz || o.startMaxSeconds < o.startMinSeconds ||
        audio.empty() || sampleRateHz <= 0.0f)
        return found;
    const int symbolSamples = static_cast<int>(std::lround(mode.symbolSeconds * sampleRateHz));
    const size_t fftSize = NextPowerOfTwo(static_cast<size_t>(symbolSamples) * 4);
    const double binsPerHz = static_cast<double>(fftSize) / sampleRateHz;
    const size_t usefulBins =
        std::min(fftSize / 2, static_cast<size_t>((o.freqMaxHz + mode.tones * mode.toneSpacingHz) * binsPerHz) + 2);

    // Neighbouring start times and symbols share many windows, so each window's spectrum is worked out once.
    std::unordered_map<long long, std::vector<float>> spectra;
    std::vector<std::complex<float>> buffer;
    const auto spectrumAt = [&](long long start) -> const std::vector<float>* {
        if (start < 0 || start + symbolSamples > static_cast<long long>(audio.size())) return nullptr;
        if (const auto it = spectra.find(start); it != spectra.end()) return &it->second;
        buffer.assign(fftSize, {0.0f, 0.0f});
        for (int n = 0; n < symbolSamples; ++n) buffer[static_cast<size_t>(n)] = {audio[static_cast<size_t>(start + n)], 0.0f};
        Fft(buffer);
        std::vector<float> magnitude(usefulBins);
        for (size_t i = 0; i < usefulBins; ++i) magnitude[i] = std::abs(buffer[i]);
        return &spectra.emplace(start, std::move(magnitude)).first->second;
    };

    const size_t freqCount = static_cast<size_t>((o.freqMaxHz - o.freqMinHz) / o.freqStepHz) + 1;
    std::vector<SyncCandidate> bestPerFreq(freqCount, SyncCandidate{0.0, 0.0, 0.0});
    const int timeCount = static_cast<int>(std::floor((o.startMaxSeconds - o.startMinSeconds) / o.timeStepSeconds + 0.5)) + 1;
    const int minSymbolsHeard = static_cast<int>(mode.sync.size()) * 2 / 3;   // a start time mostly outside the audio proves nothing
    std::vector<const std::vector<float>*> window(mode.sync.size());
    for (int t = 0; t < timeCount; ++t) {
        const double startTime = o.startMinSeconds + t * o.timeStepSeconds;
        int heard = 0;
        for (size_t s = 0; s < mode.sync.size(); ++s) {
            window[s] = spectrumAt(std::llround((startTime + mode.sync[s].framePosition * mode.symbolSeconds) * sampleRateHz));
            if (window[s]) ++heard;
        }
        if (heard < minSymbolsHeard) continue;
        for (size_t f = 0; f < freqCount; ++f) {
            const double freq = o.freqMinHz + static_cast<double>(f) * o.freqStepHz;
            double wanted = 0.0, all = 0.0;
            for (size_t s = 0; s < mode.sync.size(); ++s) {
                if (!window[s]) continue;
                for (int tone = 0; tone < mode.tones; ++tone) {
                    const auto bin = static_cast<size_t>(std::llround((freq + tone * mode.toneSpacingHz) * binsPerHz));
                    if (bin >= usefulBins) continue;
                    const double magnitude = (*window[s])[bin];
                    all += magnitude;
                    if (tone == mode.sync[s].tone) wanted += magnitude;
                }
            }
            const double others = (all - wanted) / (mode.tones - 1);
            if (others <= 1e-9) continue;   // silence
            const double score = wanted / others;
            if (score > bestPerFreq[f].score) bestPerFreq[f] = {freq, startTime, score};
        }
    }

    constexpr double kMinScore = 1.25;   // plain noise scores about 1
    for (size_t f = 0; f < freqCount; ++f) {
        const double score = bestPerFreq[f].score;
        if (score < kMinScore) continue;
        if (f > 0 && bestPerFreq[f - 1].score > score) continue;              // a neighbour fits the same signal better
        if (f + 1 < freqCount && bestPerFreq[f + 1].score >= score) continue;
        found.push_back(bestPerFreq[f]);
    }
    std::sort(found.begin(), found.end(), [](const SyncCandidate& a, const SyncCandidate& b) { return a.score > b.score; });
    if (found.size() > static_cast<size_t>(std::max(0, o.maxCandidates))) found.resize(static_cast<size_t>(std::max(0, o.maxCandidates)));
    return found;
}

// Trying hundreds of candidates gives chance far more goes at producing a word that passes the 14-bit CRC, so a decode that has
// to overrule too much of what was received is refused.
constexpr int kMaxCorrectedBits = 36;

int CorrectedBits(const std::array<float, 174>& llr, const std::array<bool, 174>& codeword) {
    int count = 0;
    for (size_t i = 0; i < codeword.size(); ++i)
        if ((llr[i] < 0.0f) != codeword[i]) ++count;
    return count;
}

std::string MessageKey(const StandardMessageFields& f) {
    return f.call1 + (f.call1SlashR ? "/R " : " ") + f.call2 + (f.call2SlashR ? "/R " : " ") + (f.ackR ? "R " : "") + f.gridOrReport;
}

// Takes one decoded station out of the audio. `model` is its transmission rebuilt from the decoded message (complex, unit size,
// starting `startSeconds` into the audio, near the right frequency).
//  1. The search only placed it to the nearest few Hz and hundredths of a second, so the best small correction of each is found.
//  2. Its strength and phase, which fade and drift, are followed by smoothing audio x conj(model) over `smoothSeconds`.
//  3. That much of the model is taken away.
void Subtract(std::vector<float>& audio, float sampleRateHz, const std::vector<std::complex<float>>& model, double startSeconds,
              double smoothSeconds) {
    const long long total = static_cast<long long>(audio.size());
    const long long length = static_cast<long long>(model.size());
    const long long nominal = std::llround(startSeconds * sampleRateHz);
    const long long block = std::max<long long>(1, std::llround(0.01 * sampleRateHz));   // 10 ms: plenty for a few Hz of error
    const auto product = [&](long long n, long long start) -> std::complex<float> {
        const long long at = start + n;
        if (at < 0 || at >= total) return {};
        return audio[static_cast<size_t>(at)] * std::conj(model[static_cast<size_t>(n)]);
    };

    long long bestStart = nominal;
    double bestOffsetHz = 0.0, bestPower = -1.0;
    std::vector<std::complex<double>> blocks(static_cast<size_t>(length / block) + 1);
    const size_t perChunk = 100;   // one second summed in step
    for (int shift = -5; shift <= 5; ++shift) {
        const long long start = nominal + shift * std::llround(0.002 * sampleRateHz);
        std::fill(blocks.begin(), blocks.end(), std::complex<double>{});
        for (long long n = 0; n < length; ++n) blocks[static_cast<size_t>(n / block)] += product(n, start);
        for (double offset = -2.0; offset <= 2.001; offset += 0.125) {
            const std::complex<double> turn = std::polar(1.0, -2.0 * std::numbers::pi * offset * block / sampleRateHz);
            std::complex<double> phasor = 1.0, sum = 0.0;
            double power = 0.0;
            for (size_t b = 0; b < blocks.size(); ++b) {
                sum += blocks[b] * phasor;
                phasor *= turn;
                if ((b + 1) % perChunk == 0 || b + 1 == blocks.size()) {
                    power += std::norm(sum);
                    sum = 0.0;
                }
            }
            if (power > bestPower) {
                bestPower = power;
                bestStart = start;
                bestOffsetHz = offset;
            }
        }
    }

    std::vector<std::complex<double>> turned(static_cast<size_t>(length));
    const std::complex<double> step = std::polar(1.0, 2.0 * std::numbers::pi * bestOffsetHz / sampleRateHz);
    std::complex<double> phasor = 1.0;
    for (long long n = 0; n < length; ++n) {
        turned[static_cast<size_t>(n)] = std::complex<double>(model[static_cast<size_t>(n)]) * phasor;
        phasor *= step;
    }

    // Running sums, so each sample's smoothed value is two subtractions. Parts outside the audio carry no weight.
    std::vector<std::complex<double>> heard(static_cast<size_t>(length) + 1);
    std::vector<double> weight(static_cast<size_t>(length) + 1);
    for (long long n = 0; n < length; ++n) {
        const auto i = static_cast<size_t>(n);
        const long long at = bestStart + n;
        const bool inside = at >= 0 && at < total;
        heard[i + 1] = heard[i] + (inside ? static_cast<double>(audio[static_cast<size_t>(at)]) * std::conj(turned[i]) : 0.0);
        weight[i + 1] = weight[i] + (inside ? std::norm(turned[i]) : 0.0);
    }
    const long long half = std::max<long long>(1, std::llround(smoothSeconds * sampleRateHz / 2.0));
    for (long long n = 0; n < length; ++n) {
        const long long at = bestStart + n;
        if (at < 0 || at >= total) continue;
        const auto from = static_cast<size_t>(std::max<long long>(0, n - half));
        const auto to = static_cast<size_t>(std::min(length, n + half));
        const double w = weight[to] - weight[from];
        if (w <= 1e-9) continue;
        const std::complex<double> strength = 2.0 * (heard[to] - heard[from]) / w;
        audio[static_cast<size_t>(at)] -= static_cast<float>((strength * turned[static_cast<size_t>(n)]).real());
    }
}

template <typename Llrs, typename Snr, typename Model>
std::vector<SignalDecode> DecodeAll(const std::vector<float>& audio, float sampleRateHz, const Mode& mode,
                                    const MultiDecodeOptions& options, bool whitened, Llrs&& computeLlrs, Snr&& computeSnr,
                                    Model&& buildModel, double smoothSeconds) {
    std::vector<SignalDecode> out;
    std::unordered_map<std::string, size_t> seen;
    std::vector<float> left = audio;   // what has not been accounted for yet
    for (int pass = 0; pass < std::max(1, options.passes); ++pass) {
        const size_t before = out.size();
        for (const SyncCandidate& candidate : FindCandidates(left, sampleRateHz, mode, options)) {
            const std::array<float, 174> llr = computeLlrs(left, sampleRateHz, candidate);
            const auto codeword = DecodeLdpc174(llr);
            if (!codeword || CorrectedBits(llr, *codeword) > kMaxCorrectedBits) continue;
            std::array<bool, 91> messagePlusCrc{};
            for (size_t i = 0; i < messagePlusCrc.size(); ++i) messagePlusCrc[i] = (*codeword)[i];
            const auto message = VerifyAndStripCrc14(messagePlusCrc);
            if (!message) continue;
            const auto fields = UnpackStandardMessage(whitened ? Ft4Whiten(*message) : *message);
            if (!fields) continue;
            const SignalDecode decode{*fields, candidate.baseFrequencyHz, candidate.startTimeSeconds,
                                      computeSnr(left, sampleRateHz, candidate, *codeword)};
            // One signal is found at several nearby frequencies: keep each message once, from where it was heard best.
            const auto [it, isNew] = seen.try_emplace(MessageKey(*fields), out.size());
            if (isNew) {
                out.push_back(decode);
                if (options.passes > 1)
                    Subtract(left, sampleRateHz, buildModel(*codeword, static_cast<float>(candidate.baseFrequencyHz), sampleRateHz),
                             candidate.startTimeSeconds, smoothSeconds);
            } else if (pass == 0 && decode.snrDb > out[it->second].snrDb) {   // later passes only see what is left of it
                out[it->second] = decode;
            }
        }
        if (out.size() == before) break;   // nothing new: nothing more was uncovered
    }
    std::sort(out.begin(), out.end(), [](const SignalDecode& a, const SignalDecode& b) { return a.snrDb > b.snrDb; });
    return out;
}

} // namespace

std::vector<SignalDecode> DecodeFt8Signals(const std::vector<float>& audio, float sampleRateHz, const MultiDecodeOptions& options) {
    const Mode mode{Ft8SyncSymbols(), static_cast<double>(kFt8SymbolPeriodSeconds), static_cast<double>(kFt8ToneSpacingHz), 8};
    const auto model = [](const std::array<bool, 174>& codeword, float toneHz, float rate) {
        return GenerateFt8Phasor(BuildTransmittedSymbols(CodewordToSymbols(codeword)), toneHz, rate);
    };
    return DecodeAll(audio, sampleRateHz, mode, options, false, ComputeFt8Llrs, ComputeFt8Snr, model, 0.32);
}

std::vector<SignalDecode> DecodeFt4Signals(const std::vector<float>& audio, float sampleRateHz, const MultiDecodeOptions& options) {
    const Mode mode{Ft4SyncSymbols(), static_cast<double>(kFt4SymbolPeriodSeconds), static_cast<double>(kFt4ToneSpacingHz), 4};
    const auto model = [](const std::array<bool, 174>& codeword, float toneHz, float rate) {
        return GenerateFt4Phasor(Ft4BuildTransmittedSymbols(Ft4CodewordToSymbols(codeword)), toneHz, rate);
    };
    return DecodeAll(audio, sampleRateHz, mode, options, true, ComputeFt4Llrs, ComputeFt4Snr, model, 0.24);
}

} // namespace hl2::ft8
