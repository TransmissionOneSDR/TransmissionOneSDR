#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <random>

#include "hl2/hf/listener.hpp"
#include "hl2/hf/navtex.hpp"
#include "hl2/hf/weather_fax.hpp"

namespace {

std::uint8_t CodeFor(char c) {
    for (const auto& code : hl2::hf::ccir476::kCodes)
        if (code.letter == c) return code.bits;
    return 0x5c;
}

// The bits as a station sends them: phasing, then each character twice, five places apart.
std::vector<int> NavtexBits(const std::string& message) {
    namespace c = hl2::hf::ccir476;
    std::vector<std::uint8_t> first(16, c::kRep);
    first.push_back(c::kLetters);
    bool figures = false;
    for (const char ch : message) {
        std::uint8_t code = 0;
        bool isFigure = false;
        for (const auto& k : c::kCodes) {
            if (k.letter == ch) code = k.bits;
            else if (k.figure == ch) { code = k.bits; isFigure = true; }
        }
        if (ch != ' ' && isFigure != figures) {
            first.push_back(isFigure ? c::kFigures : c::kLetters);
            figures = isFigure;
        }
        first.push_back(code ? code : CodeFor(' '));
    }
    first.insert(first.end(), 6, CodeFor(' '));
    std::vector<int> bits;
    for (std::size_t slot = 0; slot < 2 * first.size(); ++slot) {
        std::uint8_t code = c::kAlpha;
        if (slot % 2 == 0) code = first[slot / 2];
        else if (slot >= 5 && first[(slot - 5) / 2] != c::kRep) code = first[(slot - 5) / 2];
        for (int n = 0; n < 7; ++n) bits.push_back((code >> n) & 1);
    }
    return bits;
}

} // namespace

TEST_CASE("NAVTEX text is read through noise, whichever way up the tones are", "[hf]") {
    const std::string message = "ZCZC GA42\nGALE WARNING 1200 UTC\nNNNN";
    for (const bool upsideDown : {false, true}) {
        std::vector<float> audio;
        std::mt19937 random(7);
        std::normal_distribution<float> noise(0.0f, 0.2f);
        double phase = 0.0;
        for (const int bit : NavtexBits(message))
            for (int n = 0; n < 480; ++n) {
                phase += 2.0 * std::numbers::pi * ((bit == 1) != upsideDown ? 1085.0 : 915.0) / 48000.0;
                audio.push_back(0.3f * static_cast<float>(std::sin(phase)) + noise(random));
            }
        hl2::hf::NavtexDecoder decoder;
        std::string text;
        decoder.Process(audio, text);
        INFO(text);
        CHECK(text.find(message) != std::string::npos);
    }
}

TEST_CASE("NAVTEX prints nothing from noise alone", "[hf]") {
    std::mt19937 random(11);
    std::normal_distribution<float> noise(0.0f, 0.3f);
    std::vector<float> audio(48000 * 30);
    for (float& v : audio) v = noise(random);
    hl2::hf::NavtexDecoder decoder;
    std::string text;
    decoder.Process(audio, text);
    CHECK(text.size() < 20);
}

TEST_CASE("Weather fax turns the two tones into black and white points", "[hf]") {
    std::vector<float> audio;
    double phase = 0.0;
    for (int line = 0; line < 4; ++line)
        for (int n = 0; n < 24000; ++n) {
            phase += 2.0 * std::numbers::pi * (n < 12000 ? 1500.0 : 2300.0) / 48000.0;
            audio.push_back(static_cast<float>(0.5 * std::sin(phase)));
        }
    hl2::hf::WeatherFax fax;
    std::vector<std::vector<std::uint8_t>> lines;
    fax.Process(audio, lines);
    REQUIRE(lines.size() >= 3);
    CHECK(lines[2].size() == hl2::hf::WeatherFax::kWidth);
    CHECK(lines[2][450] < 15);
    CHECK(lines[2][1350] > 240);
}

TEST_CASE("Asking the weather listener for the mode it is in keeps the line it is drawing", "[hf]") {
    hl2::hf::Listener listener;
    std::vector<std::vector<std::uint8_t>> lines;
    std::string text;
    bool locked = false;
    const std::vector<float> quarterSecond(12000, 0.0f);   // half a fax line
    listener.SetMode(hl2::hf::Listener::Mode::Fax);
    listener.Feed(quarterSecond);
    listener.SetMode(hl2::hf::Listener::Mode::Fax);        // the window shown again
    listener.Feed(std::vector<float>(12100, 0.0f));
    listener.Take(lines, text, locked);
    CHECK(lines.size() == 1);
}
