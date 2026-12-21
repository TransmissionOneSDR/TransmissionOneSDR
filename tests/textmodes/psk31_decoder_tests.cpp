#include "hl2/textmodes/psk31_decoder.hpp"

#include <cmath>
#include <numbers>
#include <random>
#include <set>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using hl2::textmodes::Psk31Decoder;

namespace {

constexpr double kRate = 48000.0;
constexpr double kBaud = 31.25;

// BPSK31 audio for `text`: idle (reversals) first, then each character's varicode followed by "00", then idle again. The phase flips at
// the symbol boundaries for a 0 bit and the amplitude follows a raised cosine through every boundary, so it dips to nothing at a flip.
std::vector<float> Psk31(const std::string& text, double carrierHz, double leadSeconds, float noise, double carrierDriftHz = 0.0) {
    std::vector<int> bits(static_cast<size_t>(leadSeconds * kBaud), 0);
    for (char c : text) {
        const std::string code = Psk31Decoder::VaricodeOf(c);
        for (char b : code) bits.push_back(b == '1' ? 1 : 0);
        bits.push_back(0);
        bits.push_back(0);
    }
    for (int i = 0; i < 40; ++i) bits.push_back(0);

    std::vector<int> value(bits.size());
    int v = 1;
    for (size_t k = 0; k < bits.size(); ++k) {
        if (bits[k] == 0) v = -v;
        value[k] = v;
    }

    const double symbolSamples = kRate / kBaud;
    const size_t total = static_cast<size_t>(static_cast<double>(bits.size()) * symbolSamples);
    std::vector<float> out(total);
    std::mt19937 rng(5);
    std::normal_distribution<float> gauss(0.0f, noise);
    double phase = 0.0;
    for (size_t n = 0; n < total; ++n) {
        const double position = static_cast<double>(n) / symbolSamples - 0.5; // in symbols from the first symbol's centre
        double b;
        if (position <= 0.0) {
            b = value[0];
        } else {
            const size_t k = static_cast<size_t>(position);
            const double u = position - static_cast<double>(k);
            const double w = 0.5 * (1.0 + std::cos(std::numbers::pi * u));
            const int next = k + 1 < value.size() ? value[k + 1] : value[k];
            b = value[k] * w + next * (1.0 - w);
        }
        out[n] = 0.4f * static_cast<float>(b * std::sin(phase)) + gauss(rng);
        phase += 2.0 * std::numbers::pi * (carrierHz + carrierDriftHz) / kRate;
    }
    return out;
}

std::string Decode(Psk31Decoder& decoder, const std::vector<float>& audio) {
    std::string text;
    for (size_t i = 0; i < audio.size(); i += 960) {
        decoder.Process(audio.data() + i, std::min<size_t>(960, audio.size() - i));
        text += decoder.TakeText();
    }
    return text;
}

} // namespace

TEST_CASE("PSK31: the varicode table is the standard one", "[psk31][textmodes]") {
    std::set<std::string> seen;
    for (int c = 0; c < 128; ++c) {
        const std::string code = Psk31Decoder::VaricodeOf(static_cast<char>(c));
        REQUIRE(!code.empty());
        CHECK(code.front() == '1');
        CHECK(code.back() == '1');
        CHECK(code.find("00") == std::string::npos); // "00" ends a character, so it cannot occur inside one
        CHECK(seen.insert(code).second);              // all different
        CHECK(Psk31Decoder::CharOfVaricode(code) == static_cast<char>(c));
    }
    CHECK(Psk31Decoder::VaricodeOf(' ') == "1");
    CHECK(Psk31Decoder::VaricodeOf('e') == "11");
    CHECK(Psk31Decoder::VaricodeOf('t') == "101");
    CHECK(Psk31Decoder::VaricodeOf('o') == "111");
    CHECK(Psk31Decoder::VaricodeOf('a') == "1011");
    CHECK(Psk31Decoder::VaricodeOf('\r') == "11111");
    CHECK(Psk31Decoder::CharOfVaricode("0101") == '\0'); // not a code
}

TEST_CASE("PSK31: a clean signal on the set carrier is read back", "[psk31][textmodes]") {
    Psk31Decoder decoder(kRate);
    decoder.SetCarrierHz(1000.0);
    const std::string sent = "CQ CQ DE W1AW W1AW K";
    const std::string got = Decode(decoder, Psk31(" " + sent + " ", 1000.0, 3.0, 0.0f));
    INFO("decoded: [" << got << "] locked=" << decoder.Locked() << " snr=" << decoder.SnrDb() << " carrier=" << decoder.CarrierHz());
    CHECK(got.find(sent) != std::string::npos);
    CHECK(decoder.SnrDb() > 10.0);
}

TEST_CASE("PSK31: a carrier a few Hz off is followed", "[psk31][textmodes]") {
    Psk31Decoder decoder(kRate);
    decoder.SetCarrierHz(1000.0);
    const std::string sent = "The quick brown fox jumps over the lazy dog 0123456789";
    const std::string got = Decode(decoder, Psk31(" " + sent + " ", 1003.0, 4.0, 0.0f));
    INFO("decoded: [" << got << "] locked=" << decoder.Locked() << " snr=" << decoder.SnrDb() << " carrier=" << decoder.CarrierHz());
    CHECK(got.find(sent) != std::string::npos);
    CHECK(std::abs(decoder.CarrierHz() - 1003.0) < 3.0);
}

TEST_CASE("PSK31: it reads through noise", "[psk31][textmodes]") {
    Psk31Decoder decoder(kRate);
    decoder.SetCarrierHz(1500.0);
    const std::string sent = "CQ CQ CQ DE K1ABC K1ABC PSE K";
    // Tone amplitude 0.4 against noise sigma 0.3 over the whole 24 kHz: roughly 0 dB in 2500 Hz, about +15 dB in the 31 Hz signal.
    const std::string got = Decode(decoder, Psk31(" " + sent + " ", 1500.0, 4.0, 0.3f));
    INFO("decoded: [" << got << "] locked=" << decoder.Locked() << " snr=" << decoder.SnrDb() << " carrier=" << decoder.CarrierHz());
    // The first characters after the decoder locks on may be lost; the rest must be right.
    CHECK(got.find("CQ CQ DE K1ABC K1ABC PSE K") != std::string::npos);
}

TEST_CASE("PSK31: auto-carrier finds a signal by itself", "[psk31][textmodes]") {
    Psk31Decoder decoder(kRate);
    decoder.SetCarrierHz(2200.0); // wrong on purpose
    decoder.SetAutoCarrier(true);
    const std::string sent = "CQ DE W1AW W1AW K";
    const std::string got = Decode(decoder, Psk31(" " + sent + " ", 1234.0, 8.0, 0.01f));
    INFO("decoded: " << got);
    CHECK(got.find(sent) != std::string::npos);
    CHECK(std::abs(decoder.CarrierHz() - 1234.0) < 5.0);
}

TEST_CASE("PSK31: noise decodes to nothing", "[psk31][textmodes]") {
    Psk31Decoder decoder(kRate);
    decoder.SetCarrierHz(1000.0);
    std::mt19937 rng(9);
    std::normal_distribution<float> gauss(0.0f, 0.2f);
    std::vector<float> noise(static_cast<size_t>(kRate * 15));
    for (float& v : noise) v = gauss(rng);
    CHECK(Decode(decoder, noise).empty());
    CHECK_FALSE(decoder.Locked());
}
