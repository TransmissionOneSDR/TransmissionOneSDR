#include "hl2/textmodes/rtty_decoder.hpp"

#include <cmath>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using hl2::textmodes::RttyDecoder;

namespace {

constexpr double kRate = 48000.0;

// The ITA2 code (and whether it is a figure) for a character, found by searching the decoder's own table.
bool CodeFor(char c, int& code, bool& figures) {
    for (int f = 0; f < 2; ++f)
        for (int k = 1; k < 32; ++k)
            if (RttyDecoder::Baudot(k, f == 1) == c) {
                code = k;
                figures = f == 1;
                return true;
            }
    return false;
}

// Audio of `text` sent as 45.45 baud RTTY: `leadSeconds` of idle mark, each character as start + 5 data bits (LSB first) + 1.5 stop bits,
// then a second of idle. Phase-continuous FSK between the two tones.
std::vector<float> Rtty(const std::string& text, double markHz, double spaceHz, double leadSeconds, float noise, double baud = 45.45) {
    const double bit = kRate / baud;
    std::vector<int> levels; // per bit-fraction of 1/4: 1 = mark, 0 = space
    auto addBits = [&](int level, double bits) { levels.insert(levels.end(), static_cast<size_t>(std::lround(bits * 4)), level); };
    addBits(1, leadSeconds * baud);
    bool figures = false;
    bool first = true;
    auto sendCode = [&](int code) {
        addBits(0, 1.0);
        for (int b = 0; b < 5; ++b) addBits((code >> b) & 1, 1.0);
        addBits(1, 1.5);
    };
    for (char c : text) {
        int code = 0;
        bool fig = false;
        if (!CodeFor(c, code, fig)) continue;
        if (c == ' ' || c == '\n') fig = figures; // the same code in both sets: no shift needed
        if (first || fig != figures) {
            sendCode(fig ? 27 : 31);
            figures = fig;
            first = false;
        }
        sendCode(code);
    }
    addBits(1, 45.45); // a second of idle

    std::vector<float> out;
    out.reserve(levels.size() * static_cast<size_t>(bit / 4) + 16);
    std::mt19937 rng(11);
    std::normal_distribution<float> gauss(0.0f, noise);
    double phase = 0.0;
    double sampleAccumulator = 0.0;
    for (int level : levels) {
        sampleAccumulator += bit / 4.0;
        const size_t n = static_cast<size_t>(sampleAccumulator);
        sampleAccumulator -= static_cast<double>(n);
        const double step = 2.0 * std::numbers::pi * (level ? markHz : spaceHz) / kRate;
        for (size_t i = 0; i < n; ++i) {
            out.push_back(0.4f * static_cast<float>(std::sin(phase)) + gauss(rng));
            phase += step;
        }
    }
    return out;
}

std::string Decode(RttyDecoder& decoder, const std::vector<float>& audio) {
    std::string text;
    for (size_t i = 0; i < audio.size(); i += 960) {
        decoder.Process(audio.data() + i, std::min<size_t>(960, audio.size() - i));
        text += decoder.TakeText();
    }
    return text;
}

} // namespace

TEST_CASE("RTTY: the Baudot table holds the usual characters", "[rtty][textmodes]") {
    CHECK(RttyDecoder::Baudot(1, false) == 'E');
    CHECK(RttyDecoder::Baudot(1, true) == '3');
    CHECK(RttyDecoder::Baudot(3, false) == 'A');
    CHECK(RttyDecoder::Baudot(4, false) == ' ');
    CHECK(RttyDecoder::Baudot(22, true) == '0');
    CHECK(RttyDecoder::Baudot(27, false) == 0); // figures shift is not a character
    CHECK(RttyDecoder::Baudot(31, false) == 0);
}

TEST_CASE("RTTY: a clean message is read back", "[rtty][textmodes]") {
    RttyDecoder decoder(kRate);
    decoder.Configure(2125.0, 170.0, 45.45);
    const std::string sent = "CQ CQ DE W1AW W1AW K";
    CHECK(Decode(decoder, Rtty(sent, 2125.0, 2295.0, 1.0, 0.0f)) == sent);
}

TEST_CASE("RTTY: figures and punctuation come through the shifts", "[rtty][textmodes]") {
    RttyDecoder decoder(kRate);
    decoder.Configure(2125.0, 170.0, 45.45);
    const std::string sent = "RYRYRY UR RST 599 TU 73";
    CHECK(Decode(decoder, Rtty(sent, 2125.0, 2295.0, 1.0, 0.0f)) == sent);
}

TEST_CASE("RTTY: it reads through noise", "[rtty][textmodes]") {
    RttyDecoder decoder(kRate);
    decoder.Configure(2125.0, 170.0, 45.45);
    const std::string sent = "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG";
    // Tone amplitude 0.4 against noise sigma 0.25 over the whole 24 kHz: about 0 dB in a 2500 Hz bandwidth.
    const std::string got = Decode(decoder, Rtty(sent, 2125.0, 2295.0, 1.0, 0.25f));
    size_t matches = 0;
    for (size_t i = 0; i < std::min(got.size(), sent.size()); ++i)
        if (got[i] == sent[i]) ++matches;
    CHECK(got.size() >= sent.size() - 2);
    CHECK(matches >= sent.size() * 8 / 10);
}

TEST_CASE("RTTY: reversed tones (lower tone is space) decode with the reverse option", "[rtty][textmodes]") {
    RttyDecoder decoder(kRate);
    decoder.Configure(2295.0, 170.0, 45.45, /*reverse=*/true);
    const std::string sent = "CQ DE K1ABC";
    CHECK(Decode(decoder, Rtty(sent, 2295.0, 2125.0, 1.0, 0.0f)) == sent);
}

TEST_CASE("RTTY: auto-tune finds the tone pair by itself", "[rtty][textmodes]") {
    RttyDecoder decoder(kRate);
    decoder.Configure(1500.0, 170.0, 45.45); // wrong on purpose
    decoder.SetAutoTune(true);
    const std::string sent = "CQ DE W1AW K";
    // A long run of RYRY (both tones, alternating) first so there is something to find, then the message.
    const std::string lead(120, 'R');
    std::string withLead;
    for (int i = 0; i < 60; ++i) withLead += "RY";
    const std::string got = Decode(decoder, Rtty(withLead + " " + sent, 2125.0, 2295.0, 0.5, 0.01f));
    INFO("decoded: " << got.substr(0, 60) << " ... " << got.substr(got.size() > 60 ? got.size() - 60 : 0));
    CHECK(got.find(sent) != std::string::npos);
    CHECK(std::abs(decoder.MarkHz() - 2125.0) < 15.0);
}

TEST_CASE("RTTY: silence and noise decode to nothing", "[rtty][textmodes]") {
    RttyDecoder decoder(kRate);
    decoder.Configure(2125.0, 170.0, 45.45);
    std::mt19937 rng(3);
    std::normal_distribution<float> gauss(0.0f, 0.1f);
    std::vector<float> noise(static_cast<size_t>(kRate * 10));
    for (float& v : noise) v = gauss(rng);
    CHECK(Decode(decoder, noise).empty());
}
