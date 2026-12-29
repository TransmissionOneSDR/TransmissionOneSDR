#include "hl2/textmodes/sstv_decoder.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace hl2::textmodes;

namespace {

constexpr double kRate = 48000.0;

// A test picture with smooth colour changes, some hard edges and a white bar: the sort of thing the decoder has to follow.
std::vector<std::uint8_t> TestPicture(SstvMode mode) {
    const int width = SstvWidth(mode), height = SstvHeight(mode);
    std::vector<std::uint8_t> rgb(static_cast<size_t>(width) * static_cast<size_t>(height) * 3);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            std::uint8_t* p = &rgb[(static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 3];
            p[0] = static_cast<std::uint8_t>(x * 255 / (width - 1));
            p[1] = static_cast<std::uint8_t>(y * 255 / (height - 1));
            p[2] = static_cast<std::uint8_t>(128 + 100 * std::sin(0.05 * x + 0.03 * y));
            if (y > height / 3 && y < height / 3 + 12) p[0] = p[1] = p[2] = 255;     // a white bar
            if (x > width / 3 && x < width / 3 + width / 10 && y > height / 2) { p[0] = 250; p[1] = 20; p[2] = 20; } // a red block with hard edges
        }
    return rgb;
}

double MeanError(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b, int width, int firstRow = 2) {
    if (a.size() != b.size() || a.empty()) return 1e9;
    double sum = 0.0;
    size_t n = 0;
    for (size_t i = static_cast<size_t>(firstRow) * static_cast<size_t>(width) * 3; i < a.size(); ++i, ++n) sum += std::fabs(static_cast<double>(a[i]) - b[i]);
    return sum / static_cast<double>(n);
}

// How much error is fair for a mode: the shared-colour modes and the short-pixel ones are blurrier than the first Martin and Scottie.
double Tolerance(SstvMode mode) {
    switch (SstvSpecOf(mode).kind) {
    case SstvKind::Martin:
    case SstvKind::Scottie: return mode == SstvMode::MartinM1 || mode == SstvMode::ScottieS1 ? 6.0 : 8.0;
    case SstvKind::Robot36: return 14.0;
    case SstvKind::Robot72: return 10.0;
    case SstvKind::Pd: return mode == SstvMode::Pd120 || mode == SstvMode::Pd180 || mode == SstvMode::Pd240 || mode == SstvMode::Pd290 ? 14.0 : 10.0;
    }
    return 10.0;
}

void Feed(SstvDecoder& decoder, const std::vector<float>& audio) {
    for (size_t i = 0; i < audio.size(); i += 960) decoder.Process(audio.data() + i, std::min<size_t>(960, audio.size() - i));
}

std::vector<float> WithSilence(std::vector<float> audio) {
    audio.insert(audio.begin(), static_cast<size_t>(kRate * 0.7), 0.0f);
    audio.insert(audio.end(), static_cast<size_t>(kRate * 0.5), 0.0f);
    return audio;
}

// The audio played back with a sound card clock that is `ppm` parts per million fast (linear resampling).
std::vector<float> Resample(const std::vector<float>& in, double ppm) {
    const double ratio = 1.0 + ppm * 1e-6;
    std::vector<float> out;
    out.reserve(in.size());
    for (double pos = 0.0; pos + 1.0 < static_cast<double>(in.size()); pos += ratio) {
        const auto i = static_cast<size_t>(pos);
        const double frac = pos - static_cast<double>(i);
        out.push_back(static_cast<float>(in[i] * (1.0 - frac) + in[i + 1] * frac));
    }
    return out;
}

} // namespace

TEST_CASE("SSTV decode: every mode reads its own picture back", "[sstv][textmodes][decoder]") {
    for (int m = 0; m < kSstvModeCount; ++m) {
        const auto mode = static_cast<SstvMode>(m);
        CAPTURE(SstvModeName(mode));
        const auto picture = TestPicture(mode);
        SstvDecoder decoder(kRate);
        Feed(decoder, WithSilence(GenerateSstvAudio(picture, mode, kRate)));
        CHECK(decoder.PicturesStarted() == 1);
        CHECK(decoder.Mode() == mode);
        CHECK(decoder.TakeFinished());
        CHECK_FALSE(decoder.TakeFinished()); // only once
        CHECK(decoder.LinesDone() == SstvHeight(mode));
        const double error = MeanError(picture, decoder.Picture(), SstvWidth(decoder.Mode()));
        CAPTURE(error);
        // Robot 36 shares colour between two lines and two pixels, so it is allowed more error than the sequential modes.
        CHECK(error < Tolerance(mode));
    }
}

TEST_CASE("SSTV decode: a sound card clock that is off does not slant the picture", "[sstv][textmodes][decoder]") {
    const auto picture = TestPicture(SstvMode::MartinM2);
    const auto audio = WithSilence(GenerateSstvAudio(picture, SstvMode::MartinM2, kRate));
    for (double ppm : {-300.0, 300.0}) {
        CAPTURE(ppm);
        SstvDecoder decoder(kRate);
        Feed(decoder, Resample(audio, ppm));
        CHECK(decoder.LinesDone() == 256);
        CHECK(MeanError(picture, decoder.Picture(), SstvWidth(decoder.Mode())) < 9.0);
    }
}

TEST_CASE("SSTV decode: it copes with noise", "[sstv][textmodes][decoder]") {
    const auto picture = TestPicture(SstvMode::MartinM2);
    auto audio = WithSilence(GenerateSstvAudio(picture, SstvMode::MartinM2, kRate));
    std::mt19937 rng(3);
    std::normal_distribution<float> noise(0.0f, 0.1f); // tone amplitude 0.9: about 25 dB over 24 kHz of noise
    for (float& s : audio) s += noise(rng);
    SstvDecoder decoder(kRate);
    Feed(decoder, audio);
    CHECK(decoder.PicturesStarted() == 1);
    CHECK(decoder.LinesDone() == 256);
    CHECK(MeanError(picture, decoder.Picture(), SstvWidth(decoder.Mode())) < 16.0);
}

TEST_CASE("SSTV decode: silence and noise start nothing", "[sstv][textmodes][decoder]") {
    SstvDecoder decoder(kRate);
    std::vector<float> silence(static_cast<size_t>(kRate * 3), 0.0f);
    Feed(decoder, silence);
    std::mt19937 rng(9);
    std::normal_distribution<float> noise(0.0f, 0.3f);
    std::vector<float> hiss(static_cast<size_t>(kRate * 5));
    for (float& s : hiss) s = noise(rng);
    Feed(decoder, hiss);
    CHECK(decoder.PicturesStarted() == 0);
    CHECK_FALSE(decoder.Receiving());
    CHECK(decoder.Picture().empty());
}

TEST_CASE("SSTV decode: the hearing readout sees a leader tone", "[sstv][textmodes][decoder]") {
    SstvDecoder decoder(kRate);
    std::vector<float> leader(static_cast<size_t>(kRate * 0.6));
    for (size_t i = 0; i < leader.size(); ++i) leader[i] = 0.5f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 1900.0 * static_cast<double>(i) / kRate));
    Feed(decoder, leader);
    CHECK(decoder.LeaderMilliseconds() > 250);
    CHECK(decoder.LastToneHz() == Catch::Approx(1900.0).margin(60.0));
    CHECK(decoder.RejectedHeaders() == 0);
}

TEST_CASE("SSTV decode: two pictures in a row", "[sstv][textmodes][decoder]") {
    const auto first = TestPicture(SstvMode::Robot36);
    const auto second = TestPicture(SstvMode::MartinM2);
    SstvDecoder decoder(kRate);
    Feed(decoder, WithSilence(GenerateSstvAudio(first, SstvMode::Robot36, kRate)));
    CHECK(decoder.TakeFinished());
    CHECK(decoder.Mode() == SstvMode::Robot36);
    Feed(decoder, WithSilence(GenerateSstvAudio(second, SstvMode::MartinM2, kRate)));
    CHECK(decoder.PicturesStarted() == 2);
    CHECK(decoder.TakeFinished());
    CHECK(decoder.Mode() == SstvMode::MartinM2);
    CHECK(MeanError(second, decoder.Picture(), SstvWidth(decoder.Mode())) < 6.0);
}

