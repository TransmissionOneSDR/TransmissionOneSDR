#include "hl2/audio/tx_mic_checks.hpp"

#include <algorithm>
#include <cmath>

#include "hl2/audio/biquad.hpp"

namespace hl2::audio {

namespace {

constexpr double kSliceSeconds = 0.01;
constexpr double kLivelyEchoSeconds = 0.45;    // a furnished room heard from close by measures well under this
constexpr double kBoomyTiltDb = 10.0;          // speech has about as much at 80-250 Hz as at 500-2000 Hz
constexpr double kFarSignalToNoiseDb = 25.0;
constexpr int kPopsThatMatter = 3;

// The level of each 10 ms slice, in dB, after the filters.
std::vector<double> Envelope(std::span<const float> samples, double sampleRateHz, std::vector<Biquad> filters) {
    const auto slice = static_cast<std::size_t>(sampleRateHz * kSliceSeconds);
    std::vector<double> levels;
    double sum = 0.0;
    std::size_t count = 0;
    for (float s : samples) {
        for (auto& f : filters) s = f.ProcessSample(s);
        sum += static_cast<double>(s) * s;
        if (++count == slice) {
            levels.push_back(10.0 * std::log10(sum / static_cast<double>(slice) + 1e-12));
            sum = 0.0;
            count = 0;
        }
    }
    return levels;
}

double Percentile(std::vector<double> values, double share) {
    if (values.empty()) return -120.0;
    const auto at = static_cast<std::size_t>(share * static_cast<double>(values.size() - 1));
    std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(at), values.end());
    return values[at];
}

// Every time the voice stops, how fast what is left dies away; the middle one of those, as the time to fall 60 dB.
double EchoSeconds(const std::vector<double>& levels, double loud, double floor) {
    std::vector<double> times;
    for (std::size_t i = 0; i + 1 < levels.size(); ++i) {
        if (!(levels[i] >= loud - 10.0 && levels[i + 1] < loud - 10.0)) continue;   // the last loud slice
        std::size_t end = i;
        double lowest = levels[i];
        // A room's tail wavers, so it may rise a little above its lowest point so far; speech starting again rises further.
        for (std::size_t k = i + 1; k < levels.size() && levels[k] < lowest + 6.0 && lowest > levels[i] - 30.0 && levels[k] > floor + 5.0; ++k) {
            if (levels[k] < lowest) {
                lowest = levels[k];
                end = k;
            }
        }
        const double drop = levels[i] - levels[end];
        if (drop < 18.0) continue;   // speech came back, or the noise got in the way
        // Least-squares slope through the fall.
        const auto n = static_cast<double>(end - i + 1);
        double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
        for (std::size_t k = i; k <= end; ++k) {
            const double x = static_cast<double>(k - i) * kSliceSeconds;
            sx += x;
            sy += levels[k];
            sxx += x * x;
            sxy += x * levels[k];
        }
        const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
        if (slope < -1.0) times.push_back(60.0 / -slope);
    }
    return times.size() < 3 ? 0.0 : Percentile(times, 0.5);
}

} // namespace

MicSetupChecks CheckMicSetup(std::span<const float> speech, std::span<const float> noise, double sampleRateHz) {
    MicSetupChecks out;
    if (!(sampleRateHz > 8000.0)) return out;
    const auto filter = [](const BiquadCoeffs& coeffs) {
        Biquad b;
        b.SetCoeffs(coeffs);
        return b;
    };
    const auto highPass = [&](double hz) { return filter(MakeHighpassButterworth2(sampleRateHz, hz)); };
    const auto lowPass = [&](double hz) { return filter(MakeLowpassButterworth2(sampleRateHz, hz)); };
    const auto voice = Envelope(speech, sampleRateHz, {highPass(150.0)});
    if (voice.size() < 100) return out;
    const double loud = Percentile(voice, 0.95);
    const double floor = noise.empty() ? Percentile(voice, 0.05) : Percentile(Envelope(noise, sampleRateHz, {highPass(150.0)}), 0.5);
    std::vector<bool> speaking(voice.size());
    std::size_t slices = 0;
    for (std::size_t i = 0; i < voice.size(); ++i) {
        speaking[i] = voice[i] > std::max(loud - 25.0, floor + 6.0);
        if (speaking[i]) ++slices;
    }
    out.speechSeconds = static_cast<double>(slices) * kSliceSeconds;
    if (out.speechSeconds < 1.0 || loud < -70.0) return out;

    out.echoSeconds = EchoSeconds(voice, loud, floor);
    out.lively = out.echoSeconds > kLivelyEchoSeconds;

    const auto bass = Envelope(speech, sampleRateHz, {highPass(80.0), lowPass(250.0)});
    const auto middle = Envelope(speech, sampleRateHz, {highPass(500.0), lowPass(2000.0)});
    double bassPower = 0.0, middlePower = 0.0;
    for (std::size_t i = 0; i < speaking.size(); ++i) {
        if (!speaking[i]) continue;
        bassPower += std::pow(10.0, bass[i] / 10.0);
        middlePower += std::pow(10.0, middle[i] / 10.0);
    }
    out.bassTiltDb = 10.0 * std::log10((bassPower + 1e-12) / (middlePower + 1e-12));
    out.tooClose = out.bassTiltDb > kBoomyTiltDb;

    // A pop is a short burst below the voice, far above what is usually down there.
    const auto thump = Envelope(speech, sampleRateHz, {lowPass(60.0), lowPass(60.0)});
    const double usual = Percentile(thump, 0.5);
    for (std::size_t i = 0; i < thump.size(); ++i) {
        if (thump[i] > std::max(loud - 3.0, usual + 15.0)) {
            ++out.pops;
            i += 25;   // one thump, not one per slice
        }
    }
    out.popping = out.pops >= kPopsThatMatter;

    out.tooFar = !out.tooClose && loud - floor < kFarSignalToNoiseDb && out.lively;
    return out;
}

std::vector<std::string> MicSetupAdvice(const MicSetupChecks& checks) {
    std::vector<std::string> lines;
    if (checks.speechSeconds < 1.0) return lines;
    if (checks.tooFar) {
        lines.push_back("You may be too far from the microphone: your voice is weak and the room comes with it. Move closer, to "
                        "about a hand's width.");
    } else if (checks.lively) {
        lines.push_back("The room echoes. Move closer to the microphone, or put something soft (curtains, a blanket) behind you "
                        "and on bare walls.");
    }
    if (checks.tooClose) lines.push_back("Your voice sounds boomy, as it does very close to the microphone. Move back a few centimetres.");
    if (checks.popping) {
        lines.push_back("\"P\" and \"b\" sounds are thumping the microphone. Use a pop filter, or speak slightly past it instead of "
                        "straight into it.");
    }
    if (lines.empty()) lines.push_back("Microphone position and room: nothing to change.");
    return lines;
}

} // namespace hl2::audio
