#include "hl2/jtty/jtty_rx.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

#include "hl2/ft8/ft8_fft.hpp"
#include "hl2/jtty/jtty_modulator.hpp"

namespace hl2::jtty {

namespace {

constexpr int kSymbolSamples = 384;                       // 32 ms at 12 kHz
constexpr int kHopSamples = kSymbolSamples / 4;           // spectrogram step: a quarter symbol (8 ms)
constexpr int kFftSize = 4 * kSymbolSamples;              // 1536: bin spacing 7.8125 Hz, so one tone step is exactly 4 bins
constexpr int kBinsPerTone = 4;
constexpr double kBinHz = kDecoderSampleRateHz / kFftSize;  // 7.8125
constexpr double kToneHz = kBaud;                           // 31.25
constexpr int kFrameSamples = kFrameSymbols * kSymbolSamples;

// 1536-point forward FFT (three interleaved 512-point transforms, combined with twiddle factors).
void Fft1536(const float* in, std::vector<std::complex<float>>& out) {
    out.assign(kFftSize, {0.0f, 0.0f});
    std::vector<std::complex<float>> part[3];
    for (int r = 0; r < 3; ++r) {
        part[r].assign(512, {0.0f, 0.0f});
        for (int m = 0; m < 512; ++m) {
            const int index = 3 * m + r;
            if (index < kSymbolSamples) part[r][static_cast<size_t>(m)] = {in[index], 0.0f};
        }
        hl2::ft8::Fft(part[r]);
    }
    static const std::vector<std::complex<float>> twiddle = [] {
        std::vector<std::complex<float>> w(kFftSize);
        for (int k = 0; k < kFftSize; ++k) {
            const double angle = -2.0 * std::numbers::pi * k / kFftSize;
            w[static_cast<size_t>(k)] = {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))};
        }
        return w;
    }();
    for (int k = 0; k < kFftSize; ++k) {
        std::complex<float> sum = part[0][static_cast<size_t>(k % 512)];
        sum += twiddle[static_cast<size_t>((k * 1) % kFftSize)] * part[1][static_cast<size_t>(k % 512)];
        sum += twiddle[static_cast<size_t>((k * 2) % kFftSize)] * part[2][static_cast<size_t>(k % 512)];
        out[static_cast<size_t>(k)] = sum;
    }
}

// Energy of one tone over one symbol-long stretch starting at `start`: |sum x[n] e^(-j w n)|^2.
float ToneEnergy(std::span<const float> audio, long long start, double frequencyHz) {
    if (start < 0 || start + kSymbolSamples > static_cast<long long>(audio.size())) return 0.0f;
    const double w = 2.0 * std::numbers::pi * frequencyHz / kDecoderSampleRateHz;
    const std::complex<double> rot(std::cos(w), -std::sin(w));
    std::complex<double> phasor(1.0, 0.0), sum(0.0, 0.0);
    for (int i = 0; i < kSymbolSamples; ++i) {
        sum += static_cast<double>(audio[static_cast<size_t>(start + i)]) * phasor;
        phasor *= rot;
    }
    return static_cast<float>(std::norm(sum));
}

// Mean (over the 13 sync symbols) of the share of the four tones' energy that falls in the sync pattern's tone.
double SyncFraction(std::span<const float> audio, long long start, double f0) {
    double total = 0.0;
    for (int i = 0; i < kSyncSymbols; ++i) {
        float e[4];
        float sum = 0.0f;
        for (int k = 0; k < 4; ++k) {
            e[k] = ToneEnergy(audio, start + static_cast<long long>(i) * kSymbolSamples, f0 + k * kToneHz);
            sum += e[k];
        }
        if (sum > 0.0f) total += e[kSyncPattern[static_cast<size_t>(i)]] / sum;
    }
    return total / kSyncSymbols;
}

struct Candidate {
    double score = 0.0;
    int hop = 0;
    int bin = 0;  // spectrogram bin (absolute, 7.8125 Hz units) of tone 0
};

} // namespace

std::vector<FrameDecode> DecodeFrames(std::span<const float> audio, const DecodeOptions& options) {
    std::vector<FrameDecode> decoded;
    const long long n = static_cast<long long>(audio.size());
    if (n < kFrameSamples + kSymbolSamples) return decoded;

    const int binLo = std::max(1, static_cast<int>(std::floor(options.minFrequencyHz / kBinHz)));
    // The last bin read is binHi + 3 * kBinsPerTone, which must stay inside the half spectrum (an out-of-range search band would read past it).
    const int binHi = std::min(static_cast<int>(std::ceil(options.maxFrequencyHz / kBinHz)), kFftSize / 2 - 3 * kBinsPerTone - 1);
    const int bins = binHi + 3 * kBinsPerTone + 1 - binLo;
    if (bins <= 3 * kBinsPerTone) return decoded;
    const int hops = static_cast<int>((n - kSymbolSamples) / kHopSamples) + 1;

    // Spectrogram of symbol-long windows every quarter symbol.
    std::vector<float> spectrogram(static_cast<size_t>(hops) * static_cast<size_t>(bins));
    {
        std::vector<std::complex<float>> spectrum;
        for (int h = 0; h < hops; ++h) {
            Fft1536(audio.data() + static_cast<long long>(h) * kHopSamples, spectrum);
            float* row = spectrogram.data() + static_cast<size_t>(h) * static_cast<size_t>(bins);
            for (int b = 0; b < bins; ++b) row[b] = std::norm(spectrum[static_cast<size_t>(binLo + b)]);
        }
    }

    // Sync search: for every start hop and tone-0 bin, how much of each sync symbol's energy sits in the expected tone.
    const int lastStartHop = (static_cast<int>(n) - kFrameSamples) / kHopSamples;
    std::vector<Candidate> peaks;
    for (int h = 0; h <= lastStartHop && h + 4 * (kSyncSymbols - 1) < hops; ++h) {
        for (int b = 0; b + 3 * kBinsPerTone < bins; ++b) {
            double total = 0.0;
            for (int i = 0; i < kSyncSymbols; ++i) {
                const float* row = spectrogram.data() + static_cast<size_t>(h + 4 * i) * static_cast<size_t>(bins);
                const float expected = row[b + kBinsPerTone * kSyncPattern[static_cast<size_t>(i)]];
                const float sum = row[b] + row[b + kBinsPerTone] + row[b + 2 * kBinsPerTone] + row[b + 3 * kBinsPerTone];
                if (sum > 0.0f) total += expected / sum;
            }
            const double score = total / kSyncSymbols;
            if (score >= options.syncThreshold) peaks.push_back({score, h, binLo + b});
        }
    }
    std::sort(peaks.begin(), peaks.end(), [](const Candidate& a, const Candidate& c) { return a.score > c.score; });

    // Keep the best peaks that are not neighbours of a better one.
    std::vector<Candidate> chosen;
    for (const auto& peak : peaks) {
        bool near = false;
        for (const auto& c : chosen) {
            if (std::abs(c.bin - peak.bin) <= 2 && std::abs(c.hop - peak.hop) <= 3) { near = true; break; }
        }
        if (near) continue;
        chosen.push_back(peak);
        if (static_cast<int>(chosen.size()) >= options.maxCandidates) break;
    }

    for (const auto& cand : chosen) {
        // Tidy up the timing and frequency with exact tone energies: a coarse grid, then a finer one around the best.
        long long bestStart = static_cast<long long>(cand.hop) * kHopSamples;
        double bestFreq = cand.bin * kBinHz;
        double bestScore = -1.0;
        auto search = [&](long long startCentre, double freqCentre, int timeSteps, int timeStep, int freqSteps, double freqStep) {
            for (int dt = -timeSteps; dt <= timeSteps; ++dt) {
                for (int df = -freqSteps; df <= freqSteps; ++df) {
                    const long long start = startCentre + static_cast<long long>(dt) * timeStep;
                    const double freq = freqCentre + df * freqStep;
                    if (start < 0 || start + kFrameSamples > n) continue;
                    const double score = SyncFraction(audio, start, freq);
                    if (score > bestScore) { bestScore = score; bestStart = start; bestFreq = freq; }
                }
            }
        };
        search(bestStart, bestFreq, 4, 16, 4, 1.5);
        search(bestStart, bestFreq, 2, 8, 2, 0.6);
        if (bestScore < options.syncThreshold) continue;

        std::array<std::array<float, 4>, kDataSymbols> energies{};
        for (int s = 0; s < kDataSymbols; ++s) {
            for (int k = 0; k < 4; ++k) {
                energies[static_cast<size_t>(s)][static_cast<size_t>(k)] =
                    ToneEnergy(audio, bestStart + static_cast<long long>(kSyncSymbols + s) * kSymbolSamples, bestFreq + k * kToneHz);
            }
        }
        const auto frames = DecodeFrameEnergies(energies, 4);
        for (const auto& frame : frames) {
            uint32_t word = 0;
            bool eom = false;
            if (!SplitPayload(frame.payload, word, eom)) continue;
            const auto atom = UnpackAtom(word);
            if (!atom) continue;

            // Rough SNR: energy in the tone that was sent against the average of the other three, scaled to a 2500 Hz bandwidth.
            const auto sent = EncodePayload(frame.payload);
            double expected = 0.0, others = 0.0;
            for (int s = 0; s < kDataSymbols; ++s) {
                for (int k = 0; k < 4; ++k) {
                    const double e = energies[static_cast<size_t>(s)][static_cast<size_t>(k)];
                    if (k == sent[static_cast<size_t>(s)]) expected += e; else others += e / 3.0;
                }
            }
            const double ratio = std::max(1e-3, (expected - others) / std::max(others, 1e-12));
            FrameDecode out;
            out.payload = frame.payload;
            out.word = word;
            out.endOfMessage = eom;
            out.atom = *atom;
            out.frequencyHz = bestFreq;
            out.startSeconds = static_cast<double>(bestStart) / kDecoderSampleRateHz;
            out.snrDb = 10.0 * std::log10(ratio * kToneHz / 2500.0);
            decoded.push_back(out);
            break; // one decode per candidate
        }
    }
    return decoded;
}

// ------------------------------------------------------------------------------------------------------------------------------

namespace {

// 4:1 decimation filter, 48 kHz -> 12 kHz: windowed sinc, passband to about 4.4 kHz.
const std::vector<float>& DecimationTaps() {
    static const std::vector<float> taps = [] {
        constexpr int kTaps = 95;
        const double cutoff = 4400.0 / 48000.0;
        std::vector<float> h(kTaps);
        double sum = 0.0;
        for (int i = 0; i < kTaps; ++i) {
            const double x = i - (kTaps - 1) / 2.0;
            const double sinc = x == 0.0 ? 2.0 * cutoff : std::sin(2.0 * std::numbers::pi * cutoff * x) / (std::numbers::pi * x);
            const double window = 0.54 - 0.46 * std::cos(2.0 * std::numbers::pi * i / (kTaps - 1));
            h[static_cast<size_t>(i)] = static_cast<float>(sinc * window);
            sum += h[static_cast<size_t>(i)];
        }
        for (auto& v : h) v = static_cast<float>(v / sum);
        return h;
    }();
    return taps;
}

constexpr double kKeepSeconds = 6.0;

void AppendAtomText(std::string& text, const Atom& atom) {
    const auto rendered = RenderAtom(atom);
    if (!rendered) return;
    text += *rendered;
    if (atom.kind != AtomKind::Text5) text += ' ';
}

} // namespace

JttyReceiver::JttyReceiver(MessageCallback onMessage) : _onMessage(std::move(onMessage)) {}

void JttyReceiver::Reset() {
    for (auto& pending : _pending) Emit(pending, false);
    _pending.clear();
    // Forget the audio too: after a retune it belongs to another frequency.
    _decimated.clear();
    _filterState.clear();
    _decimatedStartSample = _totalDecimated;
    _lastSearchSample = _totalDecimated;
    _seen.clear();
}

void JttyReceiver::Emit(Pending& pending, bool complete) {
    std::string text = pending.text;
    // Cut first, as WSJT-X does: its 80 characters count the filler too.
    if (text.size() > 80) text.resize(80);
    text = StripFillerText(text);
    if (text.empty() || !_onMessage) return;
    MessageEvent event;
    event.text = text;
    event.frequencyHz = pending.frequencyHz;
    event.snrDb = pending.snrDb;
    event.frames = pending.frames;
    event.complete = complete;
    event.utcSeconds = pending.firstUtc;
    _onMessage(event);
}

void JttyReceiver::PushAudio48k(std::span<const float> samples, double nowSeconds) {
    const auto& taps = DecimationTaps();
    _filterState.insert(_filterState.end(), samples.begin(), samples.end());
    size_t consumed = 0;
    while (consumed + taps.size() <= _filterState.size()) {
        float acc = 0.0f;
        for (size_t i = 0; i < taps.size(); ++i) acc += taps[i] * _filterState[consumed + i];
        _decimated.push_back(acc);
        ++_totalDecimated;
        consumed += 4;
    }
    _filterState.erase(_filterState.begin(), _filterState.begin() + static_cast<long>(consumed));

    // Keep only the last few seconds.
    const size_t keep = static_cast<size_t>(kKeepSeconds * kDecoderSampleRateHz);
    if (_decimated.size() > keep) {
        const size_t drop = _decimated.size() - keep;
        _decimated.erase(_decimated.begin(), _decimated.begin() + static_cast<long>(drop));
        _decimatedStartSample += static_cast<long long>(drop);
    }

    if (_totalDecimated - _lastSearchSample >= kFrameSamples / 4 && _decimated.size() >= static_cast<size_t>(kFrameSamples) + kSymbolSamples) {
        _lastSearchSample = _totalDecimated;
        Search(nowSeconds);
    }
    FlushStale(static_cast<double>(_totalDecimated) / kDecoderSampleRateHz);
}

void JttyReceiver::Search(double nowSeconds) {
    const auto frames = DecodeFrames(_decimated, _options);
    for (const auto& frame : frames) {
        const double absoluteStart = (static_cast<double>(_decimatedStartSample)) / kDecoderSampleRateHz + frame.startSeconds;
        AcceptFrame(frame, absoluteStart, nowSeconds);
    }
    // Forget frames far in the past.
    const double horizon = static_cast<double>(_totalDecimated) / kDecoderSampleRateHz - 15.0;
    std::erase_if(_seen, [horizon](const Seen& s) { return s.start < horizon; });
}

void JttyReceiver::AcceptFrame(const FrameDecode& frame, double absoluteStart, double nowSeconds) {
    for (const auto& seen : _seen) {
        if (std::abs(seen.frequencyHz - frame.frequencyHz) <= 12.0 && std::abs(seen.start - absoluteStart) <= 0.05) return; // already have it
    }
    _seen.push_back({frame.frequencyHz, absoluteStart});

    Pending* match = nullptr;
    int gapFrames = 1;
    for (auto& pending : _pending) {
        for (int n = 1; n <= 3 && !match; ++n) {
            const double expected = pending.lastFrameStart + n * kFrameSeconds;
            if (std::abs(absoluteStart - expected) <= 0.1 && std::abs(pending.frequencyHz - frame.frequencyHz) <= 10.0 + 3.0 * (n - 1)) {
                match = &pending;
                gapFrames = n;
            }
        }
        if (match) break;
    }
    if (!match) {
        _pending.emplace_back();
        match = &_pending.back();
        match->frequencyHz = frame.frequencyHz;
        match->firstUtc = nowSeconds;
        match->snrDb = frame.snrDb;
    } else if (gapFrames > 1) {
        match->text += " ... ";
    }
    AppendAtomText(match->text, frame.atom);
    match->frames += 1;
    match->lastFrameStart = absoluteStart;
    match->frequencyHz = frame.frequencyHz;
    match->snrDb = std::max(match->snrDb, frame.snrDb);

    if (frame.endOfMessage) {
        Emit(*match, true);
        _pending.erase(_pending.begin() + (match - _pending.data()));
    }
}

void JttyReceiver::FlushStale(double absoluteNow) {
    for (size_t i = 0; i < _pending.size();) {
        if (absoluteNow - _pending[i].lastFrameStart > 3.0 * kFrameSeconds + kFrameSeconds) {
            Emit(_pending[i], false);
            _pending.erase(_pending.begin() + static_cast<long>(i));
        } else {
            ++i;
        }
    }
}

} // namespace hl2::jtty
