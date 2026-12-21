#include "hl2/cw/cw_decoder.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using hl2::cw::CwDecoder;

namespace {
constexpr double kRate = 48000.0;

// Keys a message at the given dot length: tone while the key is down, silence (with optional noise) while it is up.
std::vector<float> Keyed(const std::string& morse, double dotMs, double toneHz, float noiseAmp) {
    std::vector<float> out;
    unsigned seed = 12345;
    auto push = [&](double ms, bool on) {
        const size_t n = static_cast<size_t>(ms * kRate / 1000.0);
        for (size_t i = 0; i < n; ++i) {
            const double t = static_cast<double>(out.size()) / kRate;
            float v = on ? 0.5f * static_cast<float>(std::sin(2.0 * std::numbers::pi * toneHz * t)) : 0.0f;
            seed = seed * 1664525u + 1013904223u;
            v += noiseAmp * (static_cast<float>(seed >> 8) / static_cast<float>(1 << 24) - 0.5f);
            out.push_back(v);
        }
    };
    push(300, false);
    for (const char c : morse) {
        if (c == '.') { push(dotMs, true); push(dotMs, false); }
        else if (c == '-') { push(3 * dotMs, true); push(dotMs, false); }
        else if (c == ' ') push(2 * dotMs, false);      // 1 + 2 = a three-dot character gap
        else if (c == '/') push(6 * dotMs, false);      // a word gap
    }
    push(1000, false);
    return out;
}

std::string Decode(const std::vector<float>& audio) {
    CwDecoder decoder(kRate);
    std::string text;
    for (size_t i = 0; i < audio.size(); i += 960) {
        decoder.Process(audio.data() + i, std::min<size_t>(960, audio.size() - i));
        text += decoder.TakeText();
    }
    return text;
}
} // namespace

TEST_CASE("The Morse table maps patterns to characters", "[cw]") {
    REQUIRE(CwDecoder::Lookup(".-") == "A");
    REQUIRE(CwDecoder::Lookup("-----") == "0");
    REQUIRE(CwDecoder::Lookup("...-.-") == "<SK>");
    REQUIRE(CwDecoder::Lookup("........").empty());
}

TEST_CASE("The CW decoder reads a clean call sign", "[cw]") {
    // CQ DE K1ABC
    const std::string morse = "-.-. --.- / -.. . / -.- .---- .- -... -.-.";
    const std::string text = Decode(Keyed(morse, 60.0, 700.0, 0.0f));
    REQUIRE(text.find("CQ DE K1ABC") != std::string::npos);
}

TEST_CASE("The CW decoder follows the tone and the speed", "[cw]") {
    CwDecoder decoder(kRate);
    const auto audio = Keyed("-.-. --.- / -.-. --.- / -.-. --.-", 48.0, 850.0, 0.0f);
    for (size_t i = 0; i < audio.size(); i += 960) decoder.Process(audio.data() + i, std::min<size_t>(960, audio.size() - i));
    REQUIRE(std::abs(decoder.ToneHz() - 850.0) <= 25.0);
    REQUIRE(std::abs(decoder.Wpm() - 25.0) < 4.0);   // 48 ms dots = 25 WPM
}

TEST_CASE("The CW decoder reads through moderate noise", "[cw]") {
    const std::string text = Decode(Keyed("-.-. --.- / -.. . / .-- ..... .--- ...-", 70.0, 600.0, 0.3f));
    REQUIRE(text.find("CQ DE W5JV") != std::string::npos);
}

TEST_CASE("The CW decoder prints nothing for noise alone", "[cw]") {
    std::vector<float> noise(48000 * 5);
    unsigned seed = 99;
    for (auto& v : noise) {
        seed = seed * 1664525u + 1013904223u;
        v = 0.3f * (static_cast<float>(seed >> 8) / static_cast<float>(1 << 24) - 0.5f);
    }
    REQUIRE(Decode(noise).empty());
}

TEST_CASE("Unread decoded text stays bounded", "[cw]") {
    CwDecoder decoder(kRate);
    // Endless "E E E ..." (dot, word gap) for more characters than the cap, never calling TakeText until the end.
    std::string morse;
    for (int i = 0; i < 4300; ++i) morse += ". ";
    // 24 ms dots keep the 6000 characters to a few minutes of audio.
    const auto audio = Keyed(morse, 24.0, 700.0, 0.0f);
    decoder.Process(audio.data(), audio.size());
    CHECK(decoder.TakeText().size() <= 4097);
}
