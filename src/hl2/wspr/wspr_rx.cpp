#include "hl2/wspr/wspr_rx.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "hl2/wspr/wspr_fec.hpp"
#include "hl2/wspr/wspr_fft.hpp"
#include "hl2/wspr/wspr_modulator.hpp"
#include "hl2/wspr/wspr_symbols.hpp"

namespace hl2::wspr {

namespace {

constexpr int kWsprSymbolCount = 162;

// Same two generator polynomials as wspr_fec.cpp's ConvolutionalEncode
// (G4JNT: "feedback taps described respectively by the 32 bit values
// 0xF2D05351 and 0xE4613C47") - the decoder below has to predict exactly
// what that encoder would have emitted for each hypothesis bit, so it
// needs the same constants; not exposed by wspr_fec.hpp since they're
// file-local there.
constexpr uint32_t kPoly0 = 0xF2D05351u;
constexpr uint32_t kPoly1 = 0xE4613C47u;

int SymbolLengthSamples(double sampleRateHz) {
    return static_cast<int>(std::lround(kWsprSymbolPeriodSeconds * sampleRateHz));
}

// One symbol window's magnitude spectrum, covering just enough bins to
// look up every tone frequency a caller might ask for between
// `freqLowHz` and `freqHighHz`.
struct SymbolSpectrum {
    std::vector<float> magnitude;
    double binHz = 0.0;
    double startHz = 0.0; // absolute frequency of magnitude[0]
};

SymbolSpectrum ComputeSymbolSpectrum(
    std::span<const float> audio, double sampleRateHz, int64_t startSample, int symbolLength, double freqLowHz,
    double freqHighHz) {
    const size_t fftSize = NextPowerOfTwo(static_cast<size_t>(symbolLength)) * 4;
    std::vector<std::complex<float>> buffer(fftSize, std::complex<float>(0.0f, 0.0f));
    for (int i = 0; i < symbolLength; ++i) {
        const int64_t sampleIndex = startSample + i;
        const float sample = (sampleIndex >= 0 && static_cast<size_t>(sampleIndex) < audio.size())
                                  ? audio[static_cast<size_t>(sampleIndex)]
                                  : 0.0f;
        buffer[static_cast<size_t>(i)] = std::complex<float>(sample, 0.0f);
    }
    Fft(buffer);

    const double binHz = sampleRateHz / static_cast<double>(fftSize);
    const size_t loBin = static_cast<size_t>(std::max(0.0, std::floor(freqLowHz / binHz)));
    const size_t hiBin = std::min(fftSize / 2, static_cast<size_t>(std::ceil(freqHighHz / binHz)) + 1);

    SymbolSpectrum spectrum;
    spectrum.binHz = binHz;
    spectrum.startHz = static_cast<double>(loBin) * binHz;
    if (loBin >= hiBin) return spectrum;   // a band above the Nyquist limit: nothing to look up (and hiBin - loBin would wrap round)
    spectrum.magnitude.reserve(hiBin - loBin);
    for (size_t bin = loBin; bin < hiBin; ++bin) spectrum.magnitude.push_back(std::abs(buffer[bin]));
    return spectrum;
}

float LookupMagnitude(const SymbolSpectrum& spectrum, double freqHz) {
    const double offsetBins = (freqHz - spectrum.startHz) / spectrum.binHz;
    if (offsetBins < 0.0) return 0.0f;
    const auto bin = static_cast<size_t>(std::lround(offsetBins));
    if (bin >= spectrum.magnitude.size()) return 0.0f;
    return spectrum.magnitude[bin];
}

} // namespace

std::optional<WsprSyncCandidate> FindWsprSync(
    std::span<const float> audio, double sampleRateHz, double freqMinHz, double freqMaxHz, double freqStepHz,
    double expectedStartSeconds, double timeSearchSeconds, double timeStepSeconds) {
    const int symbolLength = SymbolLengthSamples(sampleRateHz);
    const int64_t totalSamplesNeeded = static_cast<int64_t>(symbolLength) * kWsprSymbolCount;

    // Room for all 4 tones of the highest-frequency candidate, and for
    // the lookup at the lowest, without falling outside a symbol's
    // computed spectrum.
    const double freqGuardHz = 4.0 * kWsprToneSpacingHz;
    const double freqLowHz = std::max(0.0, freqMinHz - freqGuardHz);
    const double freqHighHz = freqMaxHz + freqGuardHz;
    const std::array<bool, 162>& syncVector = WsprSyncVector();

    std::optional<WsprSyncCandidate> best;

    for (double t = expectedStartSeconds - timeSearchSeconds; t <= expectedStartSeconds + timeSearchSeconds + 1e-9;
         t += timeStepSeconds) {
        const int64_t startSample = static_cast<int64_t>(std::llround(t * sampleRateHz));
        if (startSample < 0 || startSample + totalSamplesNeeded > static_cast<int64_t>(audio.size())) continue;

        // One FFT per symbol, computed once per time candidate and
        // reused for every frequency candidate below (the expensive
        // part of this search; see this file's own header remarks).
        std::vector<SymbolSpectrum> spectra;
        spectra.reserve(static_cast<size_t>(kWsprSymbolCount));
        for (int n = 0; n < kWsprSymbolCount; ++n) {
            spectra.push_back(ComputeSymbolSpectrum(
                audio, sampleRateHz, startSample + static_cast<int64_t>(n) * symbolLength, symbolLength, freqLowHz,
                freqHighHz));
        }

        for (double f = freqMinHz; f <= freqMaxHz + 1e-9; f += freqStepHz) {
            double score = 0.0;
            for (int n = 0; n < kWsprSymbolCount; ++n) {
                const SymbolSpectrum& spectrum = spectra[static_cast<size_t>(n)];
                const float mag0 = LookupMagnitude(spectrum, f);
                const float mag1 = LookupMagnitude(spectrum, f + kWsprToneSpacingHz);
                const float mag2 = LookupMagnitude(spectrum, f + 2.0 * kWsprToneSpacingHz);
                const float mag3 = LookupMagnitude(spectrum, f + 3.0 * kWsprToneSpacingHz);
                // Symbol[n] = Sync[n] + 2*Data[n] (wspr_symbols.hpp) - knowing Sync[n] means only tones {0,2} or
                // {1,3} are possible; a real signal should show its power concentrated in that compatible pair.
                const double compatible = syncVector[static_cast<size_t>(n)] ? (mag1 + mag3) : (mag0 + mag2);
                const double incompatible = syncVector[static_cast<size_t>(n)] ? (mag0 + mag2) : (mag1 + mag3);
                score += compatible - incompatible;
            }
            if (!best || score > best->score) best = WsprSyncCandidate{f, t, score};
        }
    }

    return best;
}

std::array<float, 162> ComputeWsprSoftBits(
    std::span<const float> audio, double sampleRateHz, const WsprSyncCandidate& sync) {
    const int symbolLength = SymbolLengthSamples(sampleRateHz);
    const int64_t startSample = static_cast<int64_t>(std::llround(sync.startTimeSeconds * sampleRateHz));
    const double freqLowHz = sync.frequencyHz;
    const double freqHighHz = sync.frequencyHz + 3.0 * kWsprToneSpacingHz;
    const std::array<bool, 162>& syncVector = WsprSyncVector();

    std::array<float, 162> softBits{};
    for (int n = 0; n < kWsprSymbolCount; ++n) {
        const SymbolSpectrum spectrum = ComputeSymbolSpectrum(
            audio, sampleRateHz, startSample + static_cast<int64_t>(n) * symbolLength, symbolLength, freqLowHz,
            freqHighHz);
        const float mag0 = LookupMagnitude(spectrum, sync.frequencyHz);
        const float mag1 = LookupMagnitude(spectrum, sync.frequencyHz + kWsprToneSpacingHz);
        const float mag2 = LookupMagnitude(spectrum, sync.frequencyHz + 2.0 * kWsprToneSpacingHz);
        const float mag3 = LookupMagnitude(spectrum, sync.frequencyHz + 3.0 * kWsprToneSpacingHz);
        // Positive favors Data[n]=1, negative favors Data[n]=0 - read directly from whichever of the two
        // sync-compatible tones has more power (see FindWsprSync's own remarks on why only two are ever possible).
        softBits[static_cast<size_t>(n)] = syncVector[static_cast<size_t>(n)] ? (mag3 - mag1) : (mag2 - mag0);
    }
    return softBits;
}

std::array<float, 162> DeinterleaveSoftBits(const std::array<float, 162>& interleaved) {
    // The literal inverse of wspr_fec.cpp's BitReverseInterleave: that
    // function scans address i=0..255, bit-reverses it to j, and on each
    // j<162 "hit" (in increasing-i order) does out[j] = bits[p++] -
    // i.e. it scatters the sequential pre-interleave bit p into the
    // scrambled position j. To undo that, walk the identical i/j scan
    // and gather interleaved[j] back into sequential position p.
    std::array<float, 162> out{};
    size_t p = 0;
    for (int i = 0; i < 256 && p < 162; ++i) {
        uint8_t src = static_cast<uint8_t>(i);
        uint8_t rev = 0;
        for (int b = 0; b < 8; ++b) {
            rev = static_cast<uint8_t>((rev << 1) | (src & 1));
            src = static_cast<uint8_t>(src >> 1);
        }
        if (rev < 162) out[p++] = interleaved[rev];
    }
    return out;
}

namespace {

struct BeamPath {
    uint32_t reg0 = 0;
    uint32_t reg1 = 0;
    std::array<bool, 81> bits{};
    float metric = 0.0f;
};

} // namespace

WsprDecodeResult DecodeConvolutional(const std::array<float, 162>& softBits) {
    constexpr int kBeamWidth = 64;

    std::vector<BeamPath> paths;
    paths.reserve(static_cast<size_t>(kBeamWidth) * 2);
    paths.emplace_back();

    for (int k = 0; k < 81; ++k) {
        const float p0 = softBits[static_cast<size_t>(2 * k)];
        const float p1 = softBits[static_cast<size_t>(2 * k) + 1];
        // The protocol's own known-all-zero 31-bit flush tail (see
        // wspr_fec.hpp's ExpandTo81Bits) - never branch on those bits,
        // which both narrows the search and is this decoder's only real
        // structural confidence signal (see wspr_rx.hpp's own remarks).
        const bool forceZero = k >= 50;
        const int hypCount = forceZero ? 1 : 2;

        std::vector<BeamPath> next;
        next.reserve(paths.size() * static_cast<size_t>(hypCount));
        for (const BeamPath& parent : paths) {
            for (int h = 0; h < hypCount; ++h) {
                const bool hypBit = h != 0;
                BeamPath child = parent;
                child.reg0 = (parent.reg0 << 1) | (hypBit ? 1u : 0u);
                child.reg1 = (parent.reg1 << 1) | (hypBit ? 1u : 0u);
                const bool predictedP0 = (std::popcount(child.reg0 & kPoly0) % 2) != 0;
                const bool predictedP1 = (std::popcount(child.reg1 & kPoly1) % 2) != 0;
                // Correlation metric: reward agreement between the soft bit's sign and the parity bit this
                // hypothesis predicts the real encoder would have emitted.
                child.metric += (predictedP0 ? p0 : -p0) + (predictedP1 ? p1 : -p1);
                child.bits[static_cast<size_t>(k)] = hypBit;
                next.push_back(child);
            }
        }

        std::sort(next.begin(), next.end(), [](const BeamPath& a, const BeamPath& b) { return a.metric > b.metric; });
        if (next.size() > static_cast<size_t>(kBeamWidth)) next.resize(static_cast<size_t>(kBeamWidth));
        paths = std::move(next);
    }

    const BeamPath& best = *std::max_element(
        paths.begin(), paths.end(), [](const BeamPath& a, const BeamPath& b) { return a.metric < b.metric; });
    return WsprDecodeResult{best.bits, best.metric};
}

namespace {
// Scores one candidate frequency against symbols [symbolStart, symbolEnd)
// only, using the exact same compatible-vs-incompatible comparison
// FindWsprSync's own full-message search uses - factored out so the
// drift estimate below can run the identical search over just a half of
// the message.
double ScoreFrequencyOverSymbolRange(
    const std::vector<SymbolSpectrum>& spectra, int symbolStart, int symbolEnd, double freqHz,
    const std::array<bool, 162>& syncVector) {
    double score = 0.0;
    for (int n = symbolStart; n < symbolEnd; ++n) {
        const SymbolSpectrum& spectrum = spectra[static_cast<size_t>(n)];
        const float mag0 = LookupMagnitude(spectrum, freqHz);
        const float mag1 = LookupMagnitude(spectrum, freqHz + kWsprToneSpacingHz);
        const float mag2 = LookupMagnitude(spectrum, freqHz + 2.0 * kWsprToneSpacingHz);
        const float mag3 = LookupMagnitude(spectrum, freqHz + 3.0 * kWsprToneSpacingHz);
        const double compatible = syncVector[static_cast<size_t>(n)] ? (mag1 + mag3) : (mag0 + mag2);
        const double incompatible = syncVector[static_cast<size_t>(n)] ? (mag0 + mag2) : (mag1 + mag3);
        score += compatible - incompatible;
    }
    return score;
}

// Best-scoring frequency within +-searchRangeHz of `centerHz`, searching
// only symbols [symbolStart, symbolEnd) - the per-half search the drift
// estimate below runs twice.
double BestFrequencyOverSymbolRange(
    const std::vector<SymbolSpectrum>& spectra, int symbolStart, int symbolEnd, double centerHz,
    double searchRangeHz, double stepHz, const std::array<bool, 162>& syncVector) {
    double bestFreq = centerHz;
    double bestScore = -std::numeric_limits<double>::infinity();
    for (double f = centerHz - searchRangeHz; f <= centerHz + searchRangeHz + 1e-9; f += stepHz) {
        const double score = ScoreFrequencyOverSymbolRange(spectra, symbolStart, symbolEnd, f, syncVector);
        if (score > bestScore) {
            bestScore = score;
            bestFreq = f;
        }
    }
    return bestFreq;
}
} // namespace

WsprSnrAndDrift ComputeWsprSnrAndDrift(std::span<const float> audio, double sampleRateHz, const WsprSyncCandidate& sync) {
    const int symbolLength = SymbolLengthSamples(sampleRateHz);
    const int64_t startSample = static_cast<int64_t>(std::llround(sync.startTimeSeconds * sampleRateHz));

    // Drift search range (+-5 Hz, matching a generously wide but still
    // cheap local search - real drift over a 110s WSPR transmission is
    // almost always well under 1 Hz) also sets how wide a band each
    // symbol's own spectrum needs to cover.
    constexpr double kDriftSearchRangeHz = 5.0;
    const double freqLowHz = sync.frequencyHz - kDriftSearchRangeHz;
    const double freqHighHz = sync.frequencyHz + 3.0 * kWsprToneSpacingHz + kDriftSearchRangeHz;
    const std::array<bool, 162>& syncVector = WsprSyncVector();

    std::vector<SymbolSpectrum> spectra;
    spectra.reserve(static_cast<size_t>(kWsprSymbolCount));
    double binHz = 0.0;
    for (int n = 0; n < kWsprSymbolCount; ++n) {
        spectra.push_back(ComputeSymbolSpectrum(
            audio, sampleRateHz, startSample + static_cast<int64_t>(n) * symbolLength, symbolLength, freqLowHz,
            freqHighHz));
        binHz = spectra.back().binHz; // identical for every symbol - same sample rate/FFT size throughout
    }

    // SNR: power (magnitude squared, not raw magnitude - power is what
    // adds linearly across independent noise contributions) at the two
    // sync-compatible tones vs the two incompatible ones, at the
    // already-known sync.frequencyHz, averaged over all 162 symbols. See
    // this function's own header remarks (wspr_rx.hpp) for why the
    // incompatible tones are a clean, signal-free noise sample.
    double sumCompatiblePower = 0.0;
    double sumIncompatiblePower = 0.0;
    for (int n = 0; n < kWsprSymbolCount; ++n) {
        const SymbolSpectrum& spectrum = spectra[static_cast<size_t>(n)];
        const float mag0 = LookupMagnitude(spectrum, sync.frequencyHz);
        const float mag1 = LookupMagnitude(spectrum, sync.frequencyHz + kWsprToneSpacingHz);
        const float mag2 = LookupMagnitude(spectrum, sync.frequencyHz + 2.0 * kWsprToneSpacingHz);
        const float mag3 = LookupMagnitude(spectrum, sync.frequencyHz + 3.0 * kWsprToneSpacingHz);
        const double pow0 = static_cast<double>(mag0) * mag0, pow1 = static_cast<double>(mag1) * mag1;
        const double pow2 = static_cast<double>(mag2) * mag2, pow3 = static_cast<double>(mag3) * mag3;
        sumCompatiblePower += syncVector[static_cast<size_t>(n)] ? (pow1 + pow3) : (pow0 + pow2);
        sumIncompatiblePower += syncVector[static_cast<size_t>(n)] ? (pow0 + pow2) : (pow1 + pow3);
    }
    const double avgCompatiblePower = sumCompatiblePower / kWsprSymbolCount;
    // Each side sums TWO tone bins, so this is power per bin, not per
    // symbol - see this function's own derivation remarks (wspr_rx.hpp)
    // for why (signal + 2*noise) - (2*noise) cleanly leaves just the
    // signal power regardless of this factor of two, as long as both
    // sides stay consistent (both are 2-bin sums here).
    const double avgIncompatiblePower = sumIncompatiblePower / kWsprSymbolCount;
    const double signalPower = std::max(0.0, avgCompatiblePower - avgIncompatiblePower);
    const double noisePowerPerBin = avgIncompatiblePower / 2.0;
    const double noisePsdPerHz = (binHz > 0.0) ? (noisePowerPerBin / binHz) : 0.0;
    const double noisePower2500Hz = noisePsdPerHz * 2500.0;

    WsprSnrAndDrift result;
    // A floor rather than -inf/NaN for an all-noise or silent recording
    // (signalPower==0 or noisePower2500Hz==0) - -40 dB reads as "nothing
    // here", consistent with this decoder's own real floor (it won't
    // decode anything genuinely that weak in the first place).
    result.snrDb = (signalPower > 0.0 && noisePower2500Hz > 0.0) ? 10.0 * std::log10(signalPower / noisePower2500Hz)
                                                                   : -40.0;

    // Drift: independent narrow frequency search over each half of the
    // message, matching real wsprd's own "drift over the duration of the
    // message" field.
    constexpr int kHalfBoundary = kWsprSymbolCount / 2;
    const double firstHalfFreq =
        BestFrequencyOverSymbolRange(spectra, 0, kHalfBoundary, sync.frequencyHz, kDriftSearchRangeHz, 0.05, syncVector);
    const double secondHalfFreq = BestFrequencyOverSymbolRange(
        spectra, kHalfBoundary, kWsprSymbolCount, sync.frequencyHz, kDriftSearchRangeHz, 0.05, syncVector);
    result.driftHz = secondHalfFreq - firstHalfFreq;

    return result;
}

std::optional<WsprMessage> DecodeWsprAudio(
    std::span<const float> audio, double sampleRateHz, double freqMinHz, double freqMaxHz, double freqStepHz,
    double expectedStartSeconds, double timeSearchSeconds, double timeStepSeconds) {
    const std::optional<WsprSyncCandidate> sync = FindWsprSync(
        audio, sampleRateHz, freqMinHz, freqMaxHz, freqStepHz, expectedStartSeconds, timeSearchSeconds,
        timeStepSeconds);
    if (!sync) return std::nullopt;

    const std::array<float, 162> interleavedSoftBits = ComputeWsprSoftBits(audio, sampleRateHz, *sync);
    const std::array<float, 162> softBits = DeinterleaveSoftBits(interleavedSoftBits);
    const WsprDecodeResult decoded = DecodeConvolutional(softBits);

    std::array<bool, 50> messageBits{};
    for (size_t i = 0; i < 50; ++i) messageBits[i] = decoded.bits[i];
    return UnpackWsprMessage(messageBits);
}

} // namespace hl2::wspr
