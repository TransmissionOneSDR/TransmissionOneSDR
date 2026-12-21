#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

#include "voice_finishing_preview.hpp"

using namespace hl2::gui;

namespace {
constexpr int kRate = 48000;

// a short "voice": a 300 Hz tone with a burst of 7 kHz hiss in the middle (the harsh "s")
std::vector<float> Voice() {
    std::vector<float> v(kRate, 0.0f);
    for (size_t i = 0; i < v.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        double x = 0.25 * std::sin(2.0 * 3.14159265358979 * 300.0 * t);
        if (i > kRate * 0.4 && i < kRate * 0.6) x += 0.5 * std::sin(2.0 * 3.14159265358979 * 7000.0 * t);
        v[i] = static_cast<float>(x);
    }
    return v;
}

double Rms(const std::vector<float>& v, size_t from, size_t to) {
    double sum = 0.0;
    for (size_t i = from; i < to && i < v.size(); ++i) sum += static_cast<double>(v[i]) * v[i];
    return std::sqrt(sum / std::max<size_t>(1, to - from));
}
}  // namespace

TEST_CASE("voice finishing preview: with nothing switched on the recording comes back unchanged", "[finishing]") {
    const auto in = Voice();
    const auto out = RenderWithFinishing(in, kRate, VoiceFinishingSettings{});
    CHECK(out == in);
    CHECK(RenderWithFinishing({}, kRate, VoiceFinishingSettings{}).empty());
}

TEST_CASE("voice finishing preview: the de-esser softens the harsh burst and leaves the length alone", "[finishing]") {
    const auto in = Voice();
    VoiceFinishingSettings s;
    s.deEsser = true;
    s.deEsserThresholdDb = -30.0;
    const auto out = RenderWithFinishing(in, kRate, s);
    REQUIRE(out.size() == in.size());
    const size_t a = static_cast<size_t>(kRate * 0.45), b = static_cast<size_t>(kRate * 0.55);
    CHECK(Rms(out, a, b) < Rms(in, a, b));   // the hissy part is quieter
}

TEST_CASE("voice finishing preview: the reverb adds a tail after the voice and each preset sounds different", "[finishing]") {
    const auto in = Voice();
    VoiceFinishingSettings dry;
    VoiceFinishingSettings s;
    s.reverb = true;
    s.reverbMix = 0.25;
    const auto out = RenderWithFinishing(in, kRate, s);
    CHECK(out.size() > in.size());                                  // room to ring out
    CHECK(Rms(out, in.size(), in.size() + kRate / 4) > 1e-4);       // something is still sounding just after the voice stopped
    CHECK(Rms(RenderWithFinishing(in, kRate, dry), in.size(), in.size() + 100) == 0.0);   // (without it: nothing after)

    std::vector<std::vector<float>> renders;
    for (const auto& preset : kReverbPresets) {
        VoiceFinishingSettings p;
        p.reverb = true;
        p.reverbDamping = preset.damping;
        p.reverbDecay = preset.decay;
        p.reverbMix = preset.mix;
        p.reverbPredelayMs = preset.predelayMs;
        renders.push_back(RenderWithFinishing(in, kRate, p));
    }
    for (size_t i = 1; i < renders.size(); ++i) CHECK(renders[i] != renders[0]);
    CHECK(Rms(renders.back(), in.size(), in.size() + kRate / 2) > Rms(renders.front(), in.size(), in.size() + kRate / 2));   // the large hall rings longer than the small room
}

// ---------------------------------------------------------------------------------------------------------------- the four newer stages (2026-11-22)
namespace {
std::vector<float> Tone(double hz, double amp, double seconds = 1.0) {
    std::vector<float> v(static_cast<size_t>(kRate * seconds));
    for (size_t i = 0; i < v.size(); ++i) v[i] = static_cast<float>(amp * std::sin(2.0 * 3.14159265358979 * hz * static_cast<double>(i) / kRate));
    return v;
}
double Peak(const std::vector<float>& v) {
    double p = 0.0;
    for (const float x : v) p = std::max(p, static_cast<double>(std::abs(x)));
    return p;
}
double Db(double ratio) { return 20.0 * std::log10(ratio); }
const size_t kSettle = kRate / 4;   // (skip the first quarter second while the filters settle)
}  // namespace

TEST_CASE("voice finishing preview: the pop filter turns a loud low thump down and leaves speech alone", "[finishing]") {
    VoiceFinishingSettings s;
    s.popFilter = true;
    s.popThresholdDb = -30.0;
    s.popDepth = 1.0;
    std::vector<float> thump = Tone(60.0, 0.8);   // a plosive: a big low-frequency burst
    const auto popped = RenderWithFinishing(thump, kRate, s);
    CHECK(Rms(popped, kSettle, kRate) < 0.5 * Rms(thump, kSettle, kRate));
    const auto speech = Tone(1000.0, 0.3);
    const auto speechOut = RenderWithFinishing(speech, kRate, s);
    CHECK(std::abs(Db(Rms(speechOut, kSettle, kRate) / Rms(speech, kSettle, kRate))) < 0.5);
}

TEST_CASE("voice finishing preview: 'as heard on the air' keeps only the passband, adds the same noise every time and leaves silence silent", "[finishing]") {
    const auto highTone = Tone(6000.0, 0.3);
    const auto heard = AsHeardOnTheAir(highTone, kRate, 300.0, 2700.0);
    CHECK(Rms(heard, kSettle, kRate) < 0.1 * Rms(highTone, kSettle, kRate));    // a 6 kHz hiss is outside a 300-2700 Hz passband
    const auto inBand = Tone(1000.0, 0.3);
    CHECK(Rms(AsHeardOnTheAir(inBand, kRate, 300.0, 2700.0), kSettle, kRate) > 0.8 * Rms(inBand, kSettle, kRate));
    CHECK(AsHeardOnTheAir(inBand, kRate, 300.0, 2700.0) == AsHeardOnTheAir(inBand, kRate, 300.0, 2700.0));   // the noise is the same each time
    const std::vector<float> silence(kRate, 0.0f);
    CHECK(Rms(AsHeardOnTheAir(silence, kRate, 300.0, 2700.0), 0, kRate) == 0.0);
}

TEST_CASE("voice finishing preview: the exciter is heard, at the same length", "[finishing]") {
    const auto in = Voice();
    VoiceFinishingSettings s;
    s.exciter = true;
    const auto out = RenderWithFinishing(in, kRate, s);
    REQUIRE(out.size() == in.size());
    CHECK(out != in);
}
