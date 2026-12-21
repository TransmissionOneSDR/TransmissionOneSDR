#include <algorithm>
#include <cmath>
#include <string>
#include "hl2/cw/morse_keyer.hpp"

#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "hl2/cw/cw_decoder.hpp"
#include "hl2/protocol/command_control_frame.hpp"
#include "hl2/protocol/tx_iq_frame.hpp"

using hl2::cw::MorseKeyer;
using hl2::protocol::CommandControlFrame;
using hl2::protocol::TxIqFrame;

namespace {
std::vector<uint8_t> AllKeys(MorseKeyer& keyer, size_t samples) {
    std::vector<uint8_t> keys(samples);
    keyer.NextKeys(keys.data(), keys.size());
    return keys;
}
size_t CountOn(const std::vector<uint8_t>& keys) {
    size_t n = 0;
    for (const auto k : keys) n += k;
    return n;
}
} // namespace

TEST_CASE("Morse patterns for characters and prosigns", "[cw][keyer]") {
    REQUIRE(MorseKeyer::PatternFor("a") == ".-");
    REQUIRE(MorseKeyer::PatternFor("5") == ".....");
    REQUIRE(MorseKeyer::PatternFor("AR") == ".-.-.");
    REQUIRE(MorseKeyer::PatternFor("~").empty());
}

TEST_CASE("The word PARIS takes 50 units, so 20 WPM is 3 seconds", "[cw][keyer]") {
    MorseKeyer keyer(20.0, 50, 48000.0);
    REQUIRE(keyer.Load("PARIS"));
    // PARIS is 43 units of keying and gaps; the seventh-unit word gap after it is not sent.
    REQUIRE_THAT(keyer.DurationSeconds(), Catch::Matchers::WithinAbs(43 * 0.06, 0.001));
}

TEST_CASE("Dots, dashes and gaps are timed in units", "[cw][keyer]") {
    MorseKeyer keyer(20.0, 50, 48000.0);   // unit = 60 ms = 2880 samples
    REQUIRE(keyer.Load("K"));              // dash dot dash
    const auto keys = AllKeys(keyer, 2880 * 12);
    // key-down: 3 + 1 + 3 = 7 units, gaps between: 2 units
    REQUIRE(CountOn(keys) == 7 * 2880);
    REQUIRE(keys[0] == 1);
    REQUIRE(keys[3 * 2880 - 1] == 1);
    REQUIRE(keys[3 * 2880] == 0);          // the gap after the dash
    REQUIRE(keys[4 * 2880] == 1);          // the dot
    REQUIRE(keyer.Done());
}

TEST_CASE("Word and character gaps", "[cw][keyer]") {
    MorseKeyer keyer(20.0, 50, 48000.0);
    REQUIRE(keyer.Load("E E"));            // dot, 7-unit word gap, dot
    const auto keys = AllKeys(keyer, 2880 * 10);
    REQUIRE(CountOn(keys) == 2 * 2880);
    REQUIRE(keys[2880 * 1] == 0);
    REQUIRE(keys[2880 * 8 - 1] == 0);
    REQUIRE(keys[2880 * 8] == 1);

    MorseKeyer chars(20.0, 50, 48000.0);
    REQUIRE(chars.Load("EE"));             // 3-unit character gap
    const auto k2 = AllKeys(chars, 2880 * 6);
    REQUIRE(k2[2880 * 4] == 1);
    REQUIRE(k2[2880 * 4 - 1] == 0);
}

TEST_CASE("Weight changes key-down time but not the overall speed", "[cw][keyer]") {
    MorseKeyer standard(20.0, 50, 48000.0);
    MorseKeyer heavy(20.0, 60, 48000.0);
    REQUIRE(standard.Load("EE"));
    REQUIRE(heavy.Load("EE"));
    REQUIRE_THAT(standard.DurationSeconds() - heavy.DurationSeconds(), Catch::Matchers::WithinAbs(-0.012, 0.0001));
    const auto a = AllKeys(standard, 48000);
    const auto b = AllKeys(heavy, 48000);
    REQUIRE(CountOn(b) > CountOn(a));
}

TEST_CASE("A lead-in is quiet and counts towards the duration", "[cw][keyer]") {
    MorseKeyer keyer(20.0, 50, 48000.0);
    REQUIRE(keyer.Load("E", 0.1));
    REQUIRE_THAT(keyer.DurationSeconds(), Catch::Matchers::WithinAbs(0.1 + 0.06, 0.001));
    std::vector<uint8_t> keys(4800);
    keyer.NextKeys(keys.data(), keys.size());
    REQUIRE(CountOn(keys) == 0);
    REQUIRE_FALSE(keyer.Done());
    std::vector<uint8_t> rest(2880);
    keyer.NextKeys(rest.data(), rest.size());
    REQUIRE(CountOn(rest) == 2880);
    REQUIRE(keyer.Done());
}

TEST_CASE("Weight leaves the character and word gaps adding up to the same speed", "[cw][keyer]") {
    MorseKeyer standard(20.0, 50, 48000.0);
    MorseKeyer heavy(20.0, 65, 48000.0);
    REQUIRE(standard.Load("E E E"));
    REQUIRE(heavy.Load("E E E"));
    // only the last element is longer, nothing else shifts
    REQUIRE_THAT(heavy.DurationSeconds() - standard.DurationSeconds(), Catch::Matchers::WithinAbs(0.06 * 0.3, 0.0005));
}

TEST_CASE("Text with nothing sendable is refused", "[cw][keyer]") {
    MorseKeyer keyer(20.0, 50, 48000.0);
    REQUIRE_FALSE(keyer.Load("~~ ^^"));
    REQUIRE(keyer.Done());
}

TEST_CASE("The keyer's output decodes back to the text", "[cw][keyer]") {
    MorseKeyer keyer(18.0, 50, 48000.0);
    REQUIRE(keyer.Load("CQ DE K1ABC"));
    std::vector<uint8_t> keys(static_cast<size_t>(keyer.DurationSeconds() * 48000.0) + 48000);
    keyer.NextKeys(keys.data(), keys.size());
    std::vector<float> audio(keys.size());
    for (size_t i = 0; i < keys.size(); ++i) audio[i] = keys[i] ? 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979 * 700.0 * static_cast<double>(i) / 48000.0)) : 0.0f;
    hl2::cw::CwDecoder decoder(48000.0);
    std::string text;
    for (size_t i = 0; i < audio.size(); i += 960) {
        decoder.Process(audio.data() + i, std::min<size_t>(960, audio.size() - i));
        text += decoder.TakeText();
    }
    REQUIRE(text.find("CQ DE K1ABC") != std::string::npos);
}

TEST_CASE("CW registers are laid out as the protocol describes", "[cw][protocol]") {
    const auto enable = CommandControlFrame::SetCwEnable(true, 100, 30);
    REQUIRE(enable[0] == 0x1E);
    REQUIRE(enable[1] == 1);
    REQUIRE(enable[2] == 100);
    REQUIRE(enable[3] == 30);
    REQUIRE(CommandControlFrame::SetCwEnable(false, 0, 0)[1] == 0);

    const auto hang = CommandControlFrame::SetCwHangAndSidetone(300, 700);   // 300 = 0b1_0010_1100, 700 = 0x2BC
    REQUIRE(hang[0] == 0x20);
    REQUIRE(hang[1] == (300 >> 2));
    REQUIRE(hang[2] == (300 & 3));
    REQUIRE(hang[3] == (700 >> 4));
    REQUIRE(hang[4] == (700 & 0xF));

    const auto keyer = CommandControlFrame::SetCwKeyer(18, 55, true, 2, true);
    REQUIRE(keyer[0] == 0x16);
    REQUIRE(keyer[2] == 0x40);
    REQUIRE(keyer[3] == ((2 << 6) | 18));
    REQUIRE(keyer[4] == (0x80 | 55));

    REQUIRE_THROWS(CommandControlFrame::SetCwEnable(true, 128, 0));
    REQUIRE_THROWS(CommandControlFrame::SetCwHangAndSidetone(1024, 600));
    REQUIRE_THROWS(CommandControlFrame::SetCwKeyer(0, 50, false, 0, false));
}

TEST_CASE("The CW key flag lands in the low bit of the I and Q words", "[cw][protocol]") {
    const std::vector<float> iq(4, 0.0f);
    const std::vector<uint8_t> key = {0, 1, 1, 0};
    std::vector<uint8_t> bytes;
    TxIqFrame::PackIntoWithCwKey(iq, iq, key, bytes);
    REQUIRE(bytes.size() == 4 * 8);
    REQUIRE((bytes[0 * 8 + 5] & 1) == 0);
    REQUIRE((bytes[1 * 8 + 5] & 1) == 1);
    REQUIRE((bytes[1 * 8 + 7] & 1) == 1);
    REQUIRE((bytes[2 * 8 + 5] & 1) == 1);
    REQUIRE((bytes[3 * 8 + 7] & 1) == 0);
    REQUIRE_THROWS(TxIqFrame::PackIntoWithCwKey(iq, iq, std::vector<uint8_t>(3), bytes));
}
