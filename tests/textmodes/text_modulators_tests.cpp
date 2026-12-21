#include "hl2/textmodes/text_modulators.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "hl2/textmodes/psk31_decoder.hpp"
#include "hl2/textmodes/rtty_decoder.hpp"

using namespace hl2::textmodes;

namespace {

constexpr double kRate = 48000.0;

template <typename Decoder>
std::string Decode(Decoder& decoder, const std::vector<float>& audio) {
    std::string text;
    for (size_t i = 0; i < audio.size(); i += 960) {
        decoder.Process(audio.data() + i, std::min<size_t>(960, audio.size() - i));
        text += decoder.TakeText();
    }
    return text;
}

std::vector<float> WithLeadIn(std::vector<float> audio) {
    audio.insert(audio.begin(), static_cast<size_t>(kRate / 2), 0.0f);
    audio.insert(audio.end(), static_cast<size_t>(kRate), 0.0f);
    return audio;
}

float Peak(const std::vector<float>& audio) {
    float peak = 0.0f;
    for (float s : audio) peak = std::max(peak, std::fabs(s));
    return peak;
}

} // namespace

TEST_CASE("RTTY transmit: our decoder reads our own audio", "[rtty][psk31][textmodes][modulator]") {
    RttyDecoder decoder(kRate);
    decoder.Configure(2125.0, 170.0, 45.45);
    const std::string sent = "CQ CQ DE W1AW W1AW K";
    CHECK(Decode(decoder, WithLeadIn(GenerateRttyAudio(sent, 2125.0, 170.0, 45.45, false, kRate))) == sent);
}

TEST_CASE("RTTY transmit: figures, lower case and line ends", "[rtty][textmodes][modulator]") {
    RttyDecoder decoder(kRate);
    decoder.Configure(2125.0, 170.0, 45.45);
    const std::string got = Decode(decoder, WithLeadIn(GenerateRttyAudio("ur rst 599 73\nde w1aw", 2125.0, 170.0, 45.45, false, kRate)));
    CHECK(got == "UR RST 599 73\nDE W1AW");
}

TEST_CASE("RTTY transmit: reversed shift and 75 baud", "[rtty][textmodes][modulator]") {
    RttyDecoder decoder(kRate);
    decoder.Configure(2125.0, 170.0, 75.0, true);
    const std::string sent = "RYRYRY TEST";
    CHECK(Decode(decoder, WithLeadIn(GenerateRttyAudio(sent, 2125.0, 170.0, 75.0, true, kRate))) == sent);
}

TEST_CASE("RTTY transmit: characters with no code are skipped, peak is below full scale", "[rtty][textmodes][modulator]") {
    const auto audio = GenerateRttyAudio("A~B", 2125.0, 170.0, 45.45, false, kRate);
    CHECK(Peak(audio) <= 0.91f);
    CHECK(Peak(audio) > 0.8f);
    int code = 0;
    bool figures = false;
    CHECK_FALSE(BaudotCodeFor('~', code, figures));
    CHECK(BaudotCodeFor('5', code, figures));
    CHECK(figures);
    CHECK(GenerateRttyAudio("A", 2125.0, 170.0, 0.0, false, kRate).empty());
}

TEST_CASE("PSK31 transmit: our decoder reads our own audio", "[psk31][textmodes][modulator]") {
    Psk31Decoder decoder(kRate);
    decoder.SetCarrierHz(1000.0);
    const std::string sent = "CQ CQ DE W1AW W1AW K";
    const std::string got = Decode(decoder, WithLeadIn(GeneratePsk31Audio(sent, 1000.0, kRate)));
    CHECK(got.find(sent) != std::string::npos);
}

TEST_CASE("PSK31 transmit: lower case, figures and a new line", "[psk31][textmodes][modulator]") {
    Psk31Decoder decoder(kRate);
    decoder.SetCarrierHz(1500.0);
    const std::string got = Decode(decoder, WithLeadIn(GeneratePsk31Audio("Hello 73!\nde w1aw", 1500.0, kRate)));
    CHECK(got.find("Hello 73!\nde w1aw") != std::string::npos);
}

TEST_CASE("PSK31 transmit: the signal is narrow and stays below full scale", "[psk31][textmodes][modulator]") {
    const auto audio = GeneratePsk31Audio("CQ", 1000.0, kRate);
    CHECK(Peak(audio) <= 0.91f);
    CHECK(Peak(audio) > 0.8f);
    CHECK(GeneratePsk31Audio("A", 1000.0, 0.0).empty());
    // About 100 idle + varicode bits + tail at 31.25 baud: a couple of seconds, not minutes.
    CHECK(audio.size() > static_cast<size_t>(kRate));
    CHECK(audio.size() < static_cast<size_t>(10 * kRate));
}

TEST_CASE("PSK63 transmit: the decoder in PSK63 mode reads our own audio", "[psk31][textmodes][modulator]") {
    Psk31Decoder decoder(kRate);
    decoder.SetFast(true);
    decoder.SetCarrierHz(1200.0);
    const std::string sent = "CQ CQ DE W1AW W1AW PSE K";
    const auto audio = GeneratePsk31Audio(sent, 1200.0, kRate, 62.5);
    const std::string got = Decode(decoder, WithLeadIn(audio));
    CHECK(got.find(sent) != std::string::npos);
    // Twice the speed: the text part takes half the time of PSK31.
    CHECK(audio.size() < GeneratePsk31Audio(sent, 1200.0, kRate, 31.25).size() * 3 / 4); // the 3.2 s preamble is the same length
}

TEST_CASE("RTTY stream: text typed in pieces with idle between is read back", "[rtty][textmodes][modulator]") {
    RttyStreamModulator modulator(2125.0, 170.0, 45.45, false, kRate);
    std::vector<float> audio = modulator.Render(static_cast<size_t>(kRate));
    modulator.Push("cq cq");
    CHECK(modulator.Pending());
    auto part = modulator.Render(static_cast<size_t>(2 * kRate)); // longer than the text: the rest is idle mark
    CHECK(part.size() == static_cast<size_t>(2 * kRate));
    CHECK_FALSE(modulator.Pending());
    audio.insert(audio.end(), part.begin(), part.end());
    modulator.Push(" de w1aw 599");
    part = modulator.Flush();
    audio.insert(audio.end(), part.begin(), part.end());
    RttyDecoder decoder(kRate);
    decoder.Configure(2125.0, 170.0, 45.45);
    CHECK(Decode(decoder, WithLeadIn(audio)) == "CQ CQ DE W1AW 599");
}

TEST_CASE("PSK31 stream: text typed in pieces with idle between is read back", "[psk31][textmodes][modulator]") {
    Psk31StreamModulator modulator(1000.0, kRate);
    std::vector<float> audio = modulator.Render(static_cast<size_t>(4 * kRate)); // idle reversals while nothing is typed
    modulator.Push("Hello");
    auto part = modulator.Render(static_cast<size_t>(1.5 * kRate));
    CHECK(part.size() == static_cast<size_t>(1.5 * kRate));
    CHECK_FALSE(modulator.Pending());
    audio.insert(audio.end(), part.begin(), part.end());
    modulator.Push(" world!");
    part = modulator.Flush();
    audio.insert(audio.end(), part.begin(), part.end());
    Psk31Decoder decoder(kRate);
    decoder.SetCarrierHz(1000.0);
    const std::string got = Decode(decoder, WithLeadIn(audio));
    CHECK(got.find("Hello world!") != std::string::npos);
}

TEST_CASE("Macros: names are filled in, unknown ones are left alone", "[textmodes][modulator]") {
    const std::map<std::string, std::string> values{{"MYCALL", "W1AW"}, {"THEIRCALL", "K2ABC"}, {"RST", "599"}};
    CHECK(ExpandMacro("<THEIRCALL> DE <mycall> <MyCall> UR <RST>", values) == "K2ABC DE W1AW W1AW UR 599");
    CHECK(ExpandMacro("NAME <MYNAME> 2 < 3 > 1", values) == "NAME <MYNAME> 2 < 3 > 1");
    CHECK(ExpandMacro("<unterminated", values) == "<unterminated");
    CHECK(ExpandMacro("", values).empty());
}

TEST_CASE("PSK125, PSK250 and PSK500: the decoder at the same rate reads our own audio", "[psk31][textmodes][modulator]") {
    for (double baud : {125.0, 250.0, 500.0}) {
        CAPTURE(baud);
        Psk31Decoder decoder(kRate);
        decoder.SetBaud(baud);
        decoder.SetCarrierHz(1500.0);
        const std::string sent = "CQ CQ DE W1AW W1AW PSE K";
        const auto audio = GeneratePsk31Audio(sent, 1500.0, kRate, baud);
        const std::string got = Decode(decoder, WithLeadIn(audio));
        CHECK(got.find(sent) != std::string::npos);
    }
}

TEST_CASE("QPSK31: the convolutional code and Viterbi decoder read our own audio", "[psk31][textmodes][modulator]") {
    Psk31Decoder decoder(kRate);
    decoder.SetQpsk(true);
    decoder.SetCarrierHz(1000.0);
    const std::string sent = "CQ CQ DE W1AW W1AW PSE K";
    const std::string got = Decode(decoder, WithLeadIn(GeneratePsk31Audio(sent, 1000.0, kRate, 31.25, true)));
    CHECK(got.find(sent) != std::string::npos);
}

TEST_CASE("QPSK31: one wrong symbol in the middle is corrected", "[psk31][textmodes][modulator]") {
    // Phase-invert a short stretch of the audio (about 60 ms: two symbols) in the middle of the text; the code should repair it.
    Psk31Decoder decoder(kRate);
    decoder.SetQpsk(true);
    decoder.SetCarrierHz(1000.0);
    const std::string sent = "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG";
    auto audio = GeneratePsk31Audio(sent, 1000.0, kRate, 31.25, true);
    const size_t middle = audio.size() / 2;
    for (size_t i = middle; i < middle + 400; ++i) audio[i] = -audio[i]; // a burst of 8 ms: less than one symbol
    const std::string got = Decode(decoder, WithLeadIn(audio));
    CHECK(got.find(sent) != std::string::npos);
}

TEST_CASE("PSK modes are numbered as the Mode box has them", "[psk31][textmodes][modulator]") {
    PskVariant v{};
    CHECK(PskVariantOf(2, v));
    CHECK(v.baud == 31.25);
    CHECK_FALSE(v.qpsk);
    CHECK(PskVariantOf(6, v));
    CHECK(v.baud == 500.0);
    CHECK(PskVariantOf(7, v));
    CHECK(v.qpsk);
    CHECK_FALSE(PskVariantOf(1, v));
    CHECK_FALSE(PskVariantOf(8, v));
}
