#include "hl2/ft8/ft8_rx.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>

#include "hl2/ft8/ft8_crc.hpp"
#include "hl2/ft8/ft8_fft.hpp"
#include "hl2/ft8/ft8_ldpc.hpp"
#include "hl2/ft8/ft8_modulator.hpp"
#include "hl2/ft8/ft8_symbols.hpp"

namespace hl2::ft8 {

namespace {

// Same required Costas array as ft8_symbols.cpp's kCostasArray (QEX paper
// Section 4) - duplicated locally rather than exposing it from that
// translation unit, since it's a 7-element protocol constant rather than
// shared logic.
constexpr std::array<uint8_t, 7> kCostasArray = {3, 1, 4, 0, 6, 5, 2};

// Frame position (0-78) of each of the 3 Costas sync blocks.
constexpr std::array<int, 3> kSyncBlockStarts = {0, 36, 72};
// Frame position (0-78) of each of the 58 data symbols, in codeword order.
int DataSymbolFramePosition(int dataIndex) { return dataIndex < 29 ? 7 + dataIndex : 43 + (dataIndex - 29); }

// Zero-padded magnitude spectrum of one symbol-period window (non-coherent
// block detection, N=1 - QEX paper Section 6). Zero-padding past
// `numSamples` out to `fftSize` doesn't add information, just interpolates
// the DFT more finely than `numSamples` alone would give (so this FFT's
// own bin spacing can be made finer than the ~6.25 Hz tone spacing without
// a longer observation window). Returns an all-zero spectrum if the
// window falls outside the available audio (a candidate too close to the
// search window's edge) - same "no evidence either way" contract the
// direct-correlation version this replaced had.
std::vector<float> MagnitudeSpectrum(const std::vector<float>& audio, long long startSample, int numSamples,
                                       size_t fftSize) {
    std::vector<std::complex<float>> buf(fftSize, std::complex<float>(0.0f, 0.0f));
    if (startSample >= 0 && startSample + numSamples <= static_cast<long long>(audio.size())) {
        for (int n = 0; n < numSamples; ++n) buf[static_cast<size_t>(n)] = {audio[static_cast<size_t>(startSample + n)], 0.0f};
    }
    Fft(buf);
    std::vector<float> mag(fftSize);
    for (size_t i = 0; i < fftSize; ++i) mag[i] = std::abs(buf[i]);
    return mag;
}

size_t BinForFrequency(double freqHz, double sampleRateHz, size_t fftSize) {
    long long bin = std::llround(freqHz * static_cast<double>(fftSize) / sampleRateHz);
    const long long n = static_cast<long long>(fftSize);
    bin = ((bin % n) + n) % n; // wrap rather than go out of bounds for a frequency outside [0, sampleRate)
    return static_cast<size_t>(bin);
}

int SymbolPeriodSamples(float sampleRateHz) {
    return static_cast<int>(std::lround(static_cast<double>(kFt8SymbolPeriodSeconds) * sampleRateHz));
}

long long FrameStartSample(double startTimeSeconds, int framePosition, float sampleRateHz) {
    return std::llround((startTimeSeconds + framePosition * static_cast<double>(kFt8SymbolPeriodSeconds)) *
                         sampleRateHz);
}

} // namespace

std::optional<SyncCandidate> FindFt8Sync(const std::vector<float>& audio, float sampleRateHz, double freqMinHz,
                                           double freqMaxHz, double freqStepHz, double searchWindowSeconds,
                                           double timeStepSeconds) {
    if (freqStepHz <= 0.0 || timeStepSeconds <= 0.0 || freqMaxHz < freqMinHz) return std::nullopt;
    const int samplesPerSymbol = SymbolPeriodSamples(sampleRateHz);
    // Zero-pad out to ~4x the symbol length for a bin spacing well under
    // the 6.25 Hz tone spacing (e.g. ~1.5 Hz at 12 kHz/1920 samples/
    // symbol) - see MagnitudeSpectrum's own remarks.
    const size_t fftSize = NextPowerOfTwo(static_cast<size_t>(samplesPerSymbol) * 4);

    SyncCandidate best;
    best.score = -std::numeric_limits<double>::infinity();
    for (double startTime = -searchWindowSeconds; startTime <= searchWindowSeconds; startTime += timeStepSeconds) {
        // One FFT per sync symbol position (21 total, independent of how
        // many frequency candidates follow) gives every candidate
        // frequency's magnitude at once - this is the whole point of the
        // FFT-based rewrite: searching a wide band no longer costs more
        // than searching a narrow one, only the time-offset search does.
        std::array<std::vector<float>, 21> spectra;
        int pos = 0;
        for (int block = 0; block < 3; ++block) {
            for (int i = 0; i < 7; ++i) {
                const int framePos = kSyncBlockStarts[static_cast<size_t>(block)] + i;
                const long long startSample = FrameStartSample(startTime, framePos, sampleRateHz);
                spectra[static_cast<size_t>(pos++)] = MagnitudeSpectrum(audio, startSample, samplesPerSymbol, fftSize);
            }
        }

        for (double freq = freqMinHz; freq <= freqMaxHz; freq += freqStepHz) {
            double score = 0.0;
            pos = 0;
            for (int block = 0; block < 3; ++block) {
                for (int i = 0; i < 7; ++i) {
                    const double expectedFreq = freq + kCostasArray[static_cast<size_t>(i)] * kFt8ToneSpacingHz;
                    const size_t bin = BinForFrequency(expectedFreq, sampleRateHz, fftSize);
                    score += spectra[static_cast<size_t>(pos++)][bin];
                }
            }
            if (score > best.score) {
                best = {freq, startTime, score};
            }
        }
    }
    return best;
}

std::array<float, 174> ComputeFt8Llrs(const std::vector<float>& audio, float sampleRateHz,
                                        const SyncCandidate& sync) {
    const int samplesPerSymbol = SymbolPeriodSamples(sampleRateHz);
    const size_t fftSize = NextPowerOfTwo(static_cast<size_t>(samplesPerSymbol) * 4);

    std::array<float, 174> llr{};
    double sumMagnitude = 0.0;
    int count = 0;
    std::array<std::array<double, 8>, 58> magnitudes{};
    for (int d = 0; d < 58; ++d) {
        const int framePos = DataSymbolFramePosition(d);
        const long long startSample = FrameStartSample(sync.startTimeSeconds, framePos, sampleRateHz);
        const auto spectrum = MagnitudeSpectrum(audio, startSample, samplesPerSymbol, fftSize);
        for (int tone = 0; tone < 8; ++tone) {
            const double freq = sync.baseFrequencyHz + tone * kFt8ToneSpacingHz;
            const double mag = spectrum[BinForFrequency(freq, sampleRateHz, fftSize)];
            magnitudes[static_cast<size_t>(d)][static_cast<size_t>(tone)] = mag;
            sumMagnitude += mag;
            ++count;
        }
    }
    // K (the paper's own "adjusted empirically" soft-metric scale factor)
    // is set relative to the mean correlation magnitude across the whole
    // transmission, so the resulting LLR scale is roughly SNR-independent
    // - verified empirically against this module's own decode tests
    // rather than against any published value (none is published).
    const double meanMagnitude = count > 0 ? sumMagnitude / count : 1.0;
    const double k = meanMagnitude > 0.0 ? 6.0 / meanMagnitude : 1.0;

    for (int d = 0; d < 58; ++d) {
        const auto& mags = magnitudes[static_cast<size_t>(d)];
        for (int bit = 0; bit < 3; ++bit) {
            const int bitShift = 2 - bit; // bit 0 is the MSB of the 3-bit Gray code
            double maxWhenOne = -std::numeric_limits<double>::infinity();
            double maxWhenZero = -std::numeric_limits<double>::infinity();
            for (int tone = 0; tone < 8; ++tone) {
                const uint8_t bits3 = GrayBitsForSymbol(static_cast<uint8_t>(tone));
                const bool bitIsOne = ((bits3 >> bitShift) & 1) != 0;
                (bitIsOne ? maxWhenOne : maxWhenZero) = std::max(bitIsOne ? maxWhenOne : maxWhenZero, mags[static_cast<size_t>(tone)]);
            }
            // LLR sign convention (ft8_ldpc.hpp): positive means bit 0 is
            // more likely - the paper's Lj is positive when xj=1 is more
            // likely, so negate it here to match.
            llr[static_cast<size_t>(3 * d + bit)] = static_cast<float>(-k * (maxWhenOne - maxWhenZero));
        }
    }
    return llr;
}

double ComputeFt8Snr(const std::vector<float>& audio, float sampleRateHz, const SyncCandidate& sync,
                       const std::array<bool, 174>& codeword) {
    const int samplesPerSymbol = SymbolPeriodSamples(sampleRateHz);
    const size_t fftSize = NextPowerOfTwo(static_cast<size_t>(samplesPerSymbol) * 4);
    const double binHz = static_cast<double>(sampleRateHz) / static_cast<double>(fftSize);

    double sumSignalPower = 0.0;
    double sumNoisePower = 0.0; // per-bin average across the 7 non-transmitted tones, summed over all 58 symbols
    for (int d = 0; d < 58; ++d) {
        const int framePos = DataSymbolFramePosition(d);
        const long long startSample = FrameStartSample(sync.startTimeSeconds, framePos, sampleRateHz);
        const auto spectrum = MagnitudeSpectrum(audio, startSample, samplesPerSymbol, fftSize);

        // Which of the 8 tones the decoded codeword says was actually
        // sent - brute-force match against GrayBitsForSymbol rather than
        // a reverse lookup table, since this only runs once per symbol
        // of one already-successful decode, not in any search's own hot
        // path.
        uint8_t bits3 = 0;
        for (int bit = 0; bit < 3; ++bit) bits3 = static_cast<uint8_t>((bits3 << 1) | (codeword[static_cast<size_t>(3 * d + bit)] ? 1 : 0));
        int transmittedTone = 0;
        for (int tone = 0; tone < 8; ++tone) {
            if (GrayBitsForSymbol(static_cast<uint8_t>(tone)) == bits3) {
                transmittedTone = tone;
                break;
            }
        }

        double noiseSum = 0.0;
        double signalMag = 0.0;
        for (int tone = 0; tone < 8; ++tone) {
            const double freq = sync.baseFrequencyHz + tone * kFt8ToneSpacingHz;
            const double mag = spectrum[BinForFrequency(freq, sampleRateHz, fftSize)];
            if (tone == transmittedTone) {
                signalMag = mag;
            } else {
                noiseSum += mag * mag;
            }
        }
        sumSignalPower += signalMag * signalMag;
        sumNoisePower += noiseSum / 7.0; // average of the 7 non-transmitted tones' power
    }

    const double avgSignalPlusNoisePower = sumSignalPower / 58.0; // the "signal" tone still carries real noise too
    const double avgNoisePower = sumNoisePower / 58.0;            // per-bin, from tones that carry no signal
    const double signalPower = std::max(0.0, avgSignalPlusNoisePower - avgNoisePower);
    const double noisePsdPerHz = (binHz > 0.0) ? (avgNoisePower / binHz) : 0.0;
    const double noisePower2500Hz = noisePsdPerHz * 2500.0;
    return (signalPower > 0.0 && noisePower2500Hz > 0.0) ? 10.0 * std::log10(signalPower / noisePower2500Hz) : -40.0;
}

std::optional<StandardMessageFields> DecodeFt8Audio(const std::vector<float>& audio, float sampleRateHz,
                                                       double freqMinHz, double freqMaxHz, double freqStepHz,
                                                       double searchWindowSeconds, double timeStepSeconds) {
    const auto sync = FindFt8Sync(audio, sampleRateHz, freqMinHz, freqMaxHz, freqStepHz, searchWindowSeconds, timeStepSeconds);
    if (!sync) return std::nullopt;

    const auto llrs = ComputeFt8Llrs(audio, sampleRateHz, *sync);
    const auto codeword = DecodeLdpc174(llrs);
    if (!codeword) return std::nullopt;

    std::array<bool, 91> messagePlusCrc{};
    for (int i = 0; i < 91; ++i) messagePlusCrc[static_cast<size_t>(i)] = (*codeword)[static_cast<size_t>(i)];
    const auto messageBits = VerifyAndStripCrc14(messagePlusCrc);
    if (!messageBits) return std::nullopt;

    return UnpackStandardMessage(*messageBits);
}

} // namespace hl2::ft8
