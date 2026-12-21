#include "hl2/textmodes/sstv_modulator.hpp"

#include <cmath>
#include <numbers>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace hl2::textmodes;

namespace {

constexpr double kRate = 48000.0;

// Power of `hz` in the samples from `startSeconds` for `lengthSeconds` (a single Goertzel bin).
double PowerAt(const std::vector<float>& audio, double startSeconds, double lengthSeconds, double hz) {
    const size_t first = static_cast<size_t>(startSeconds * kRate);
    const size_t count = static_cast<size_t>(lengthSeconds * kRate);
    double re = 0.0, im = 0.0;
    for (size_t i = 0; i < count && first + i < audio.size(); ++i) {
        const double phase = 2.0 * std::numbers::pi * hz * static_cast<double>(i) / kRate;
        re += audio[first + i] * std::cos(phase);
        im += audio[first + i] * std::sin(phase);
    }
    return (re * re + im * im) / (static_cast<double>(count) * static_cast<double>(count));
}

// The strongest of the candidate tones in a window.
double Strongest(const std::vector<float>& audio, double startSeconds, double lengthSeconds, const std::vector<double>& candidates) {
    double best = candidates.front(), bestPower = -1.0;
    for (double hz : candidates) {
        const double p = PowerAt(audio, startSeconds, lengthSeconds, hz);
        if (p > bestPower) {
            bestPower = p;
            best = hz;
        }
    }
    return best;
}

std::vector<std::uint8_t> Picture(std::uint8_t r, std::uint8_t g, std::uint8_t b, int height = 256, int width = kSstvWidth) {
    std::vector<std::uint8_t> rgb(static_cast<size_t>(width) * static_cast<size_t>(height) * 3);
    for (size_t i = 0; i < rgb.size(); i += 3) {
        rgb[i] = r;
        rgb[i + 1] = g;
        rgb[i + 2] = b;
    }
    return rgb;
}

} // namespace

TEST_CASE("SSTV: Martin M1 and M2 last as published", "[sstv][textmodes][modulator]") {
    CHECK(SstvVisCode(SstvMode::MartinM1) == 44);
    CHECK(SstvVisCode(SstvMode::MartinM2) == 40);
    CHECK(SstvDurationSeconds(SstvMode::MartinM1) == Catch::Approx(115.2).margin(0.1));
    CHECK(SstvDurationSeconds(SstvMode::MartinM2) == Catch::Approx(58.97).margin(0.1));
    const auto m2 = GenerateSstvAudio(Picture(0, 0, 0), SstvMode::MartinM2, kRate);
    CHECK(static_cast<double>(m2.size()) / kRate == Catch::Approx(SstvDurationSeconds(SstvMode::MartinM2)).margin(0.05));
}

TEST_CASE("SSTV: the VIS header spells the mode", "[sstv][textmodes][modulator]") {
    const auto audio = GenerateSstvAudio(Picture(0, 0, 0), SstvMode::MartinM1, kRate);
    const std::vector<double> all{1100.0, 1200.0, 1300.0, 1500.0, 1900.0};
    CHECK(Strongest(audio, 0.05, 0.2, all) == 1900.0);   // leader
    CHECK(Strongest(audio, 0.303, 0.004, all) == 1200.0); // break
    CHECK(Strongest(audio, 0.62, 0.015, all) == 1200.0);   // start bit
    // 44 = 0b0101100, least significant bit first: 0 0 1 1 0 1 0, then parity (three ones -> 1).
    const int expected[8] = {0, 0, 1, 1, 0, 1, 0, 1};
    for (int b = 0; b < 8; ++b) {
        const double start = 0.64 + b * 0.03 + 0.005;
        CHECK(Strongest(audio, start, 0.02, {1100.0, 1300.0}) == (expected[b] ? 1100.0 : 1300.0));
    }
}

TEST_CASE("SSTV: a line is sync, then green, blue and red scans at the right frequencies", "[sstv][textmodes][modulator]") {
    // Pure red: green and blue scans are black (1500 Hz), the red scan is white (2300 Hz).
    const auto audio = GenerateSstvAudio(Picture(255, 0, 0), SstvMode::MartinM1, kRate);
    const double lineStart = 0.3 + 0.01 + 0.3 + 0.03 + 8 * 0.03 + 0.03; // first line begins after the header
    const std::vector<double> tones{1200.0, 1500.0, 2300.0};
    CHECK(Strongest(audio, lineStart + 0.001, 0.002, tones) == 1200.0);           // sync
    const double green = lineStart + 0.004862 + 0.000572;
    CHECK(Strongest(audio, green + 0.01, 0.1, tones) == 1500.0);                  // green: black
    const double blue = green + 0.146432 + 0.000572;
    CHECK(Strongest(audio, blue + 0.01, 0.1, tones) == 1500.0);                   // blue: black
    const double red = blue + 0.146432 + 0.000572;
    CHECK(Strongest(audio, red + 0.01, 0.1, tones) == 2300.0);                    // red: full
}

TEST_CASE("SSTV: a picture of the wrong size gives no audio, and the audio stays below full scale", "[sstv][textmodes][modulator]") {
    CHECK(GenerateSstvAudio(std::vector<std::uint8_t>(10), SstvMode::MartinM1, kRate).empty());
    CHECK(GenerateSstvAudio(Picture(0, 0, 0), SstvMode::MartinM1, 0.0).empty());
    const auto audio = GenerateSstvAudio(Picture(128, 64, 200), SstvMode::MartinM2, kRate);
    float peak = 0.0f;
    for (float s : audio) peak = std::max(peak, std::fabs(s));
    CHECK(peak <= 0.91f);
}

TEST_CASE("SSTV: every mode lasts as long as it says and has its own VIS code", "[sstv][textmodes][modulator]") {
    const struct { SstvMode mode; int vis; double seconds; int width; int height; } expected[] = {
        {SstvMode::MartinM1, 44, 115.2, 320, 256}, {SstvMode::MartinM2, 40, 58.97, 320, 256}, {SstvMode::ScottieS1, 60, 110.5, 320, 256},
        {SstvMode::ScottieS2, 56, 72.0, 320, 256}, {SstvMode::Robot36, 8, 36.91, 320, 240}, {SstvMode::Robot72, 12, 72.91, 320, 240},
        {SstvMode::Pd50, 93, 50.6, 320, 256}, {SstvMode::Pd90, 99, 90.9, 320, 256}, {SstvMode::Pd120, 95, 127.0, 640, 496},
        {SstvMode::Pd160, 98, 161.8, 512, 400}, {SstvMode::Pd180, 96, 187.96, 640, 496}, {SstvMode::Pd240, 97, 248.9, 640, 496},
        {SstvMode::Pd290, 94, 289.6, 800, 616}};
    for (const auto& e : expected) {
        CAPTURE(SstvModeName(e.mode));
        CHECK(SstvVisCode(e.mode) == e.vis);
        CHECK(SstvHeight(e.mode) == e.height);
        CHECK(SstvWidth(e.mode) == e.width);
        CHECK(SstvDurationSeconds(e.mode) == Catch::Approx(e.seconds).margin(0.1));
        const auto audio = GenerateSstvAudio(Picture(10, 200, 90, e.height, e.width), e.mode, kRate);
        CHECK(static_cast<double>(audio.size()) / kRate == Catch::Approx(SstvDurationSeconds(e.mode)).margin(0.05));
    }
    // A picture of Martin's height is the wrong size for Robot 36.
    CHECK(GenerateSstvAudio(Picture(0, 0, 0, 256), SstvMode::Robot36, kRate).empty());
}

TEST_CASE("SSTV: the colour conversion round-trips", "[sstv][textmodes][modulator]") {
    for (double r : {0.0, 90.0, 255.0})
        for (double g : {0.0, 140.0, 255.0})
            for (double b : {0.0, 30.0, 255.0}) {
                double y, ry, by, r2, g2, b2;
                SstvRgbToYuv(r, g, b, y, ry, by);
                SstvYuvToRgb(y, ry, by, r2, g2, b2);
                CHECK(std::fabs(r - r2) < 3.0);
                CHECK(std::fabs(g - g2) < 3.0);
                CHECK(std::fabs(b - b2) < 3.0);
            }
}

TEST_CASE("SSTV bands: the usual frequencies and sidebands", "[sstv][textmodes][modulator]") {
    CHECK(kSstvBandCount == 5);
    CHECK(SstvBandKhz(0) == 3730.0);
    CHECK(SstvBandKhz(1) == 7043.0);
    CHECK(SstvBandKhz(2) == 14230.0);
    CHECK(SstvBandKhz(3) == 21340.0);
    CHECK(SstvBandKhz(4) == 28680.0);
    CHECK(SstvBandKhz(5) == 0.0);
    CHECK(SstvBandKhz(-1) == 0.0);
    CHECK(std::string(SstvBandName(2)) == "20 m");
    CHECK(std::string(SstvBandName(9)).empty());
    CHECK(SstvBandIsLowerSideband(0));    // 80 m and 40 m are lower sideband
    CHECK(SstvBandIsLowerSideband(1));
    CHECK_FALSE(SstvBandIsLowerSideband(2));
    CHECK_FALSE(SstvBandIsLowerSideband(4));
    CHECK_FALSE(SstvBandIsLowerSideband(7));
}

TEST_CASE("SSTV scan: the next ticked band, round and round", "[sstv][textmodes][modulator]") {
    CHECK(NextSstvScanBand(-1, 0x1F) == 0);
    CHECK(NextSstvScanBand(0, 0x1F) == 1);
    CHECK(NextSstvScanBand(4, 0x1F) == 0);           // 10 m is followed by 80 m again
    CHECK(NextSstvScanBand(-1, 0b00100) == 2);        // only 20 m ticked
    CHECK(NextSstvScanBand(2, 0b00100) == 2);         // and it stays on it
    CHECK(NextSstvScanBand(0, 0b10100) == 2);         // 80 m -> 20 m -> 10 m -> 20 m
    CHECK(NextSstvScanBand(2, 0b10100) == 4);
    CHECK(NextSstvScanBand(4, 0b10100) == 2);
    CHECK(NextSstvScanBand(3, 0) == -1);              // nothing ticked
    CHECK(NextSstvScanBand(99, 0x1F) == 0);           // an out-of-range number is treated as the last band
}

TEST_CASE("SSTV bands: America uses 3845 and 7171 kHz on 80 and 40 m only", "[sstv][textmodes][modulator]") {
    CHECK(SstvBandKhz(0, true) == 3845.0);
    CHECK(SstvBandKhz(1, true) == 7171.0);
    CHECK(SstvBandKhz(2, true) == 14230.0);
    CHECK(SstvBandKhz(3, true) == 21340.0);
    CHECK(SstvBandKhz(4, true) == 28680.0);
    CHECK(SstvBandKhz(0, false) == 3730.0);
    CHECK(SstvBandKhz(5, true) == 0.0);
    CHECK(SstvBandIsLowerSideband(0));   // the sideband does not depend on the region
}
