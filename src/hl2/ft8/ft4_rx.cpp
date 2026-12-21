#include "hl2/ft8/ft4_rx.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>

#include "hl2/ft8/ft4_modulator.hpp"
#include "hl2/ft8/ft4_symbols.hpp"
#include "hl2/ft8/ft4_whitening.hpp"
#include "hl2/ft8/ft8_crc.hpp"
#include "hl2/ft8/ft8_fft.hpp"
#include "hl2/ft8/ft8_ldpc.hpp"

namespace hl2::ft8 {

namespace {

// Same required Costas arrays as ft4_symbols.cpp's kS1-kS4 (QEX paper
// Section 4) - duplicated locally, same reasoning as ft8_rx.cpp's own
// kCostasArray duplication.
constexpr std::array<uint8_t, 4> kS1 = {0, 1, 3, 2};
constexpr std::array<uint8_t, 4> kS2 = {1, 0, 2, 3};
constexpr std::array<uint8_t, 4> kS3 = {2, 3, 1, 0};
constexpr std::array<uint8_t, 4> kS4 = {3, 2, 0, 1};

struct SyncBlock {
    int start;
    const std::array<uint8_t, 4>* costas;
};
const std::array<SyncBlock, 4> kSyncBlocks = {{{1, &kS1}, {34, &kS2}, {67, &kS3}, {100, &kS4}}};

int DataSymbolFramePosition(int dataIndex) {
    if (dataIndex < 29) return 5 + dataIndex;
    if (dataIndex < 58) return 38 + (dataIndex - 29);
    return 71 + (dataIndex - 58);
}

// Identical in structure to ft8_rx.cpp's own MagnitudeSpectrum/
// BinForFrequency/SymbolPeriodSamples/FrameStartSample - not shared
// between the two translation units because each is parameterized by a
// different mode's symbol period and isn't worth a shared header for four
// small functions with different constants baked in.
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
    bin = ((bin % n) + n) % n;
    return static_cast<size_t>(bin);
}

int SymbolPeriodSamples(float sampleRateHz) {
    return static_cast<int>(std::lround(static_cast<double>(kFt4SymbolPeriodSeconds) * sampleRateHz));
}

long long FrameStartSample(double startTimeSeconds, int framePosition, float sampleRateHz) {
    return std::llround((startTimeSeconds + framePosition * static_cast<double>(kFt4SymbolPeriodSeconds)) *
                         sampleRateHz);
}

} // namespace

std::optional<SyncCandidate> FindFt4Sync(const std::vector<float>& audio, float sampleRateHz, double freqMinHz,
                                           double freqMaxHz, double freqStepHz, double searchWindowSeconds,
                                           double timeStepSeconds) {
    if (freqStepHz <= 0.0 || timeStepSeconds <= 0.0 || freqMaxHz < freqMinHz) return std::nullopt;
    const int samplesPerSymbol = SymbolPeriodSamples(sampleRateHz);
    const size_t fftSize = NextPowerOfTwo(static_cast<size_t>(samplesPerSymbol) * 4);

    SyncCandidate best;
    best.score = -std::numeric_limits<double>::infinity();
    for (double startTime = -searchWindowSeconds; startTime <= searchWindowSeconds; startTime += timeStepSeconds) {
        std::array<std::vector<float>, 16> spectra; // 4 blocks x 4 symbols
        int pos = 0;
        for (const auto& block : kSyncBlocks) {
            for (int i = 0; i < 4; ++i) {
                const long long startSample = FrameStartSample(startTime, block.start + i, sampleRateHz);
                spectra[static_cast<size_t>(pos++)] = MagnitudeSpectrum(audio, startSample, samplesPerSymbol, fftSize);
            }
        }

        for (double freq = freqMinHz; freq <= freqMaxHz; freq += freqStepHz) {
            double score = 0.0;
            pos = 0;
            for (const auto& block : kSyncBlocks) {
                for (int i = 0; i < 4; ++i) {
                    const double expectedFreq = freq + (*block.costas)[static_cast<size_t>(i)] * kFt4ToneSpacingHz;
                    const size_t bin = BinForFrequency(expectedFreq, sampleRateHz, fftSize);
                    score += spectra[static_cast<size_t>(pos++)][bin];
                }
            }
            if (score > best.score) best = {freq, startTime, score};
        }
    }
    return best;
}

std::array<float, 174> ComputeFt4Llrs(const std::vector<float>& audio, float sampleRateHz,
                                        const SyncCandidate& sync) {
    const int samplesPerSymbol = SymbolPeriodSamples(sampleRateHz);
    const size_t fftSize = NextPowerOfTwo(static_cast<size_t>(samplesPerSymbol) * 4);

    std::array<float, 174> llr{};
    double sumMagnitude = 0.0;
    int count = 0;
    std::array<std::array<double, 4>, 87> magnitudes{};
    for (int d = 0; d < 87; ++d) {
        const int framePos = DataSymbolFramePosition(d);
        const long long startSample = FrameStartSample(sync.startTimeSeconds, framePos, sampleRateHz);
        const auto spectrum = MagnitudeSpectrum(audio, startSample, samplesPerSymbol, fftSize);
        for (int tone = 0; tone < 4; ++tone) {
            const double freq = sync.baseFrequencyHz + tone * kFt4ToneSpacingHz;
            const double mag = spectrum[BinForFrequency(freq, sampleRateHz, fftSize)];
            magnitudes[static_cast<size_t>(d)][static_cast<size_t>(tone)] = mag;
            sumMagnitude += mag;
            ++count;
        }
    }
    const double meanMagnitude = count > 0 ? sumMagnitude / count : 1.0;
    const double k = meanMagnitude > 0.0 ? 6.0 / meanMagnitude : 1.0;

    for (int d = 0; d < 87; ++d) {
        const auto& mags = magnitudes[static_cast<size_t>(d)];
        for (int bit = 0; bit < 2; ++bit) {
            const int bitShift = 1 - bit; // bit 0 is the MSB of the 2-bit Gray code
            double maxWhenOne = -std::numeric_limits<double>::infinity();
            double maxWhenZero = -std::numeric_limits<double>::infinity();
            for (int tone = 0; tone < 4; ++tone) {
                const uint8_t bits2 = Ft4GrayBitsForSymbol(static_cast<uint8_t>(tone));
                const bool bitIsOne = ((bits2 >> bitShift) & 1) != 0;
                (bitIsOne ? maxWhenOne : maxWhenZero) = std::max(bitIsOne ? maxWhenOne : maxWhenZero, mags[static_cast<size_t>(tone)]);
            }
            llr[static_cast<size_t>(2 * d + bit)] = static_cast<float>(-k * (maxWhenOne - maxWhenZero));
        }
    }
    return llr;
}

double ComputeFt4Snr(const std::vector<float>& audio, float sampleRateHz, const SyncCandidate& sync,
                       const std::array<bool, 174>& codeword) {
    const int samplesPerSymbol = SymbolPeriodSamples(sampleRateHz);
    const size_t fftSize = NextPowerOfTwo(static_cast<size_t>(samplesPerSymbol) * 4);
    const double binHz = static_cast<double>(sampleRateHz) / static_cast<double>(fftSize);

    double sumSignalPower = 0.0;
    double sumNoisePower = 0.0; // per-bin average across the 3 non-transmitted tones, summed over all 87 symbols
    for (int d = 0; d < 87; ++d) {
        const int framePos = DataSymbolFramePosition(d);
        const long long startSample = FrameStartSample(sync.startTimeSeconds, framePos, sampleRateHz);
        const auto spectrum = MagnitudeSpectrum(audio, startSample, samplesPerSymbol, fftSize);

        uint8_t bits2 = 0;
        for (int bit = 0; bit < 2; ++bit) bits2 = static_cast<uint8_t>((bits2 << 1) | (codeword[static_cast<size_t>(2 * d + bit)] ? 1 : 0));
        int transmittedTone = 0;
        for (int tone = 0; tone < 4; ++tone) {
            if (Ft4GrayBitsForSymbol(static_cast<uint8_t>(tone)) == bits2) {
                transmittedTone = tone;
                break;
            }
        }

        double noiseSum = 0.0;
        double signalMag = 0.0;
        for (int tone = 0; tone < 4; ++tone) {
            const double freq = sync.baseFrequencyHz + tone * kFt4ToneSpacingHz;
            const double mag = spectrum[BinForFrequency(freq, sampleRateHz, fftSize)];
            if (tone == transmittedTone) {
                signalMag = mag;
            } else {
                noiseSum += mag * mag;
            }
        }
        sumSignalPower += signalMag * signalMag;
        sumNoisePower += noiseSum / 3.0; // average of the 3 non-transmitted tones' power
    }

    const double avgSignalPlusNoisePower = sumSignalPower / 87.0;
    const double avgNoisePower = sumNoisePower / 87.0;
    const double signalPower = std::max(0.0, avgSignalPlusNoisePower - avgNoisePower);
    const double noisePsdPerHz = (binHz > 0.0) ? (avgNoisePower / binHz) : 0.0;
    const double noisePower2500Hz = noisePsdPerHz * 2500.0;
    return (signalPower > 0.0 && noisePower2500Hz > 0.0) ? 10.0 * std::log10(signalPower / noisePower2500Hz) : -40.0;
}

std::optional<StandardMessageFields> DecodeFt4Audio(const std::vector<float>& audio, float sampleRateHz,
                                                       double freqMinHz, double freqMaxHz, double freqStepHz,
                                                       double searchWindowSeconds, double timeStepSeconds) {
    const auto sync = FindFt4Sync(audio, sampleRateHz, freqMinHz, freqMaxHz, freqStepHz, searchWindowSeconds, timeStepSeconds);
    if (!sync) return std::nullopt;

    const auto llrs = ComputeFt4Llrs(audio, sampleRateHz, *sync);
    const auto codeword = DecodeLdpc174(llrs);
    if (!codeword) return std::nullopt;

    std::array<bool, 91> messagePlusCrc{};
    for (int i = 0; i < 91; ++i) messagePlusCrc[static_cast<size_t>(i)] = (*codeword)[static_cast<size_t>(i)];
    const auto whitenedMessage = VerifyAndStripCrc14(messagePlusCrc);
    if (!whitenedMessage) return std::nullopt;

    return UnpackStandardMessage(Ft4Whiten(*whitenedMessage));
}

} // namespace hl2::ft8
