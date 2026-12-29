#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <random>
#include <tuple>

#include "hl2/audio/replay_buffer.hpp"
#include "hl2/wspr/wspr_decoder.hpp"
#include "hl2/wspr/wspr_fano.hpp"
#include "hl2/wspr/wspr_fec.hpp"
#include "hl2/wspr/wspr_hash.hpp"
#include "hl2/wspr/wspr_message.hpp"
#include "hl2/wspr/wspr_osd.hpp"
#include "hl2/wspr/wspr_modulator.hpp"
#include "hl2/wspr/wspr_symbols.hpp"
#include "hl2/wspr/wspr_tx.hpp"

using namespace hl2::wspr;

TEST_CASE("WSPR call-sign hash is Jenkins lookup3 hashlittle", "[wspr]") {
    // Check values published with the algorithm itself.
    const char* text = "Four score and seven years ago";
    CHECK(HashLittle(text, 30, 0) == 0x17770551u);
    CHECK(HashLittle(text, 30, 1) == 0xcd628161u);
    CHECK(WsprCallHash("K1ABC") <= 0x7fffu);
    CHECK(WsprCallHash("K1ABC") != WsprCallHash("K1ABD"));

    WsprHashTable table;
    table.Remember("K1ABC");
    CHECK(table.Find(WsprCallHash("K1ABC")).value() == "K1ABC");
    CHECK_FALSE(table.Find(WsprCallHash("W9XYZ")).has_value());
}

TEST_CASE("WSPR type 2 and type 3 messages round trip", "[wspr]") {
    WsprHashTable table;

    WsprMessage standard{"K1JT", "FN20", 37};
    auto bits = PackWsprAnyMessage(standard);
    REQUIRE(bits.has_value());
    auto back = UnpackWsprAnyMessage(*bits, &table);
    REQUIRE(back.has_value());
    CHECK(back->message.type == 1);
    CHECK(back->message.callsign == "K1JT");
    CHECK(back->message.locator == "FN20");
    CHECK(back->message.powerDbm == 37);

    for (const std::string call : {"PJ4/K1ABC", "K1ABC/P", "K1ABC/7", "W1/K1ABC", "OH2/K1JT", "K1JT/15"}) {
        WsprMessage m;
        m.type = 2;
        m.callsign = call;
        m.powerDbm = 30;
        const auto packed = PackWsprAnyMessage(m);
        INFO(call);
        REQUIRE(packed.has_value());
        const auto unpacked = UnpackWsprAnyMessage(*packed, &table);
        REQUIRE(unpacked.has_value());
        CHECK(unpacked->message.type == 2);
        CHECK(unpacked->message.callsign == call);
        CHECK(unpacked->message.powerDbm == 30);
        CHECK(unpacked->plausible);
    }

    WsprMessage three;
    three.type = 3;
    three.callsign = "K1ABC";
    three.locator = "EN50WC";
    three.powerDbm = 33;
    table.Remember("K1ABC");
    const auto packed3 = PackWsprAnyMessage(three);
    REQUIRE(packed3.has_value());
    const auto unpacked3 = UnpackWsprAnyMessage(*packed3, &table);
    REQUIRE(unpacked3.has_value());
    CHECK(unpacked3->message.type == 3);
    CHECK(unpacked3->message.callsign == "<K1ABC>");
    CHECK(unpacked3->message.locator == "EN50WC");
    CHECK(unpacked3->message.powerDbm == 33);
    CHECK(unpacked3->plausible);

    // A hash nobody has told us about shows as <...>; a 4-character locator also works.
    three.callsign = "W9XYZ";
    three.locator = "FN42";
    const auto packed4 = PackWsprAnyMessage(three);
    REQUIRE(packed4.has_value());
    WsprHashTable empty;
    const auto unpacked4 = UnpackWsprAnyMessage(*packed4, &empty);
    REQUIRE(unpacked4.has_value());
    CHECK(unpacked4->message.callsign == "<...>");
    CHECK(unpacked4->message.locator == "FN42");

    CHECK(IsValidWsprPower(37));
    CHECK_FALSE(IsValidWsprPower(5));
}

namespace {

std::array<uint8_t, 162> SoftSymbolsFor(const WsprMessage& message, float amplitude, float noiseSigma, unsigned seed) {
    const auto bits = PackWsprAnyMessage(message);
    REQUIRE(bits.has_value());
    const auto coded = ConvolutionalEncode(ExpandTo81Bits(*bits));
    const auto interleaved = BitReverseInterleave(coded);
    std::mt19937 rng(seed);
    std::normal_distribution<float> noise(0.0f, noiseSigma);
    std::array<uint8_t, 162> symbols{};
    for (size_t i = 0; i < 162; ++i) {
        const float v = (interleaved[i] ? amplitude : -amplitude) + noise(rng);
        symbols[i] = static_cast<uint8_t>(std::clamp(128.0f + v, 0.0f, 255.0f));
    }
    return symbols;
}

} // namespace

TEST_CASE("WSPR Fano decoder recovers a message from soft symbols", "[wspr]") {
    const WsprMessage message{"K1JT", "FN20", 37};
    auto symbols = SoftSymbolsFor(message, 60.0f, 5.0f, 1);
    DeinterleaveSymbols(symbols);
    const auto result = FanoDecode(symbols);
    REQUIRE(result.success);
    std::array<bool, 50> payload{};
    for (size_t i = 0; i < 50; ++i) payload[i] = result.bits[i];
    const auto unpacked = UnpackWsprAnyMessage(payload, nullptr);
    REQUIRE(unpacked.has_value());
    CHECK(unpacked->message.callsign == "K1JT");
    CHECK(unpacked->message.powerDbm == 37);
    // The tail is the known zeros.
    for (size_t i = 50; i < 81; ++i) CHECK_FALSE(result.bits[i]);

    // A noisier set of symbols still decodes.
    auto noisy = SoftSymbolsFor(message, 40.0f, 38.0f, 2);
    DeinterleaveSymbols(noisy);
    const auto result2 = FanoDecode(noisy);
    CHECK(result2.success);
}

namespace {

// Builds a two-minute recording holding the given transmissions (centre frequency, level as an SNR in a 2500 Hz band, start time) in
// white Gaussian noise of unit standard deviation.
std::vector<float> BuildSlot(const std::vector<std::tuple<WsprMessage, double, double, double>>& signals, unsigned seed, int slowdown = 1) {
    const size_t kSamples = static_cast<size_t>(120 * 12000) * static_cast<size_t>(slowdown);
    std::mt19937 rng(seed);
    std::normal_distribution<double> noise(0.0, 1.0);
    std::vector<float> audio(kSamples);
    for (auto& v : audio) v = static_cast<float>(noise(rng));
    for (const auto& [message, centerHz, snrDb, startSeconds] : signals) {
        const auto tx = SynthesizeWsprAudio(message, static_cast<float>(centerHz - 1.5 * kWsprToneSpacingHz / slowdown), 12000.0f, slowdown);
        REQUIRE(tx.has_value());
        // Noise power in 2500 Hz = sigma^2 * 2500 / 6000; signal power = amplitude^2 / 2.
        const double noisePower = 2500.0 / 6000.0;
        const double amplitude = std::sqrt(2.0 * noisePower * std::pow(10.0, snrDb / 10.0));
        const size_t start = static_cast<size_t>(startSeconds * 12000.0);
        for (size_t i = 0; i < tx->size() && start + i < kSamples; ++i) audio[start + i] += static_cast<float>(amplitude * (*tx)[i]);
    }
    return audio;
}

} // namespace

TEST_CASE("WSPR slot decoder finds several signals at once", "[wspr][slow]") {
    std::vector<std::tuple<WsprMessage, double, double, double>> signals;
    signals.emplace_back(WsprMessage{"K1JT", "FN20", 37}, 1450.0, -12.0, 1.1);
    signals.emplace_back(WsprMessage{"W9XYZ", "EN50", 30}, 1500.0, -20.0, 1.0);
    signals.emplace_back(WsprMessage{"G4JNT", "IO91", 23}, 1546.0, -24.0, 1.3);
    WsprMessage compound;
    compound.type = 2;
    compound.callsign = "PJ4/K1ABC";
    compound.powerDbm = 37;
    signals.emplace_back(compound, 1570.0, -18.0, 0.9);

    const auto audio = BuildSlot(signals, 99);
    WsprHashTable hashes;
    const auto decodes = DecodeWsprSlot(audio, hashes);
    for (const auto& d : decodes) {
        std::cout << d.centerHz << " Hz  snr " << d.snrDb << "  dt " << d.dtSeconds << "  " << d.message.callsign << " " << d.message.locator << " "
                  << d.message.powerDbm << "  (type " << d.message.type << ")\n";
    }
    auto has = [&](const std::string& call) {
        for (const auto& d : decodes) if (d.message.callsign == call) return true;
        return false;
    };
    CHECK(has("K1JT"));
    CHECK(has("W9XYZ"));
    CHECK(has("G4JNT"));
    CHECK(has("PJ4/K1ABC"));
    CHECK(decodes.size() == 4);
    for (const auto& d : decodes) {
        if (d.message.callsign == "K1JT") {
            CHECK(std::abs(d.centerHz - 1450.0) < 1.0);
            CHECK(std::abs(d.dtSeconds - 0.1) < 0.2);
        }
    }

    // Pure noise decodes nothing.
    const auto quiet = BuildSlot({}, 5);
    CHECK(DecodeWsprSlot(quiet, hashes).empty());
}

TEST_CASE("WSPR slot decoder on a recording from WSJT-X (only when HL2_WSPR_SAMPLE is set)", "[wspr][sample]") {
    const char* path = std::getenv("HL2_WSPR_SAMPLE");
    if (!path) return;
    const auto wav = hl2::audio::ReadWav16(std::filesystem::path(path));
    REQUIRE(wav.has_value());
    REQUIRE(wav->sampleRateHz == 12000);
    WsprHashTable hashes;
    WsprDecoderOptions options;
    options.deepSearch = true;
    const auto decodes = DecodeWsprSlot(wav->samples, hashes, options);
    for (const auto& d : decodes) {
        std::cout << "f=" << d.centerHz << " Hz  snr=" << d.snrDb << "  dt=" << d.dtSeconds << "  drift=" << d.driftHz << "  " << d.message.callsign << " "
                  << d.message.locator << " " << d.message.powerDbm << "  type " << d.message.type << "  sync " << d.sync << "\n";
    }
    std::cout << decodes.size() << " decodes\n";
    CHECK_FALSE(decodes.empty());
}

TEST_CASE("WSPR hash table knows calls and locators it has seen", "[wspr]") {
    WsprHashTable table;
    table.Remember("K1JT", "FN20");
    table.Remember("W9XYZ");
    CHECK(table.Knows("K1JT"));
    CHECK(table.Knows("K1JT", "FN20"));
    CHECK_FALSE(table.Knows("K1JT", "FN21"));
    CHECK(table.Knows("W9XYZ"));
    CHECK_FALSE(table.Knows("W9XYZ", "EN50"));
    CHECK_FALSE(table.Knows("G4JNT"));
}

TEST_CASE("WSPR deep decoder recovers a codeword the Fano decoder gives up on", "[wspr]") {
    const WsprMessage message{"K1JT", "FN20", 37};
    const auto bits = PackWsprAnyMessage(message);
    REQUIRE(bits.has_value());
    const auto coded = ConvolutionalEncode(ExpandTo81Bits(*bits));

    // Error-free symbols of varied reliability: every depth returns the transmitted codeword exactly.
    std::array<uint8_t, 162> clean{};
    for (size_t i = 0; i < 162; ++i) {
        const int strength = 30 + static_cast<int>((i * 37) % 90);
        clean[i] = static_cast<uint8_t>(coded[i] ? 128 + strength : 128 - strength);
    }
    for (int depth = 0; depth <= 5; ++depth) {
        const auto r = OsdDecode(clean, depth);
        INFO("depth " << depth);
        CHECK(r.hardErrors == 0);
        for (size_t i = 0; i < 162; ++i) CHECK(r.codeword[i] == (coded[i] ? 1 : 0));
    }

    // Noisy symbols with a few confidently wrong bits among the reliable ones: order-0 is wrong, deeper searches put it right.
    int recovered[6] = {};
    for (unsigned seed = 1; seed <= 20; ++seed) {
        std::mt19937 rng(seed);
        std::normal_distribution<float> noise(0.0f, 50.0f);
        std::array<uint8_t, 162> symbols{};
        for (size_t i = 0; i < 162; ++i) {
            const float v = (coded[i] ? 40.0f : -40.0f) + noise(rng);
            symbols[i] = static_cast<uint8_t>(std::clamp(128.0f + v, 0.0f, 255.0f));
        }
        for (int depth = 0; depth <= 5; ++depth) {
            const auto r = OsdDecode(symbols, depth);
            bool same = true;
            for (size_t i = 0; i < 162; ++i) same = same && r.codeword[i] == (coded[i] ? 1 : 0);
            if (same) ++recovered[depth];
        }
    }
    std::cout << "OSD recovered of 20 by depth:";
    for (int d = 0; d <= 5; ++d) std::cout << " " << recovered[d];
    std::cout << "\n";
    CHECK(recovered[3] >= recovered[0]);
    CHECK(recovered[5] >= recovered[3]);
    CHECK(recovered[3] > 0);
}

TEST_CASE("WSPR-15 slot decoder finds signals in a 15-minute recording", "[wspr][slow]") {
    std::vector<std::tuple<WsprMessage, double, double, double>> signals;
    signals.emplace_back(WsprMessage{"K1JT", "FN20", 37}, 1597.0, -14.0, 1.1);
    signals.emplace_back(WsprMessage{"W9XYZ", "EN50", 30}, 1612.5, -22.0, 1.0);
    signals.emplace_back(WsprMessage{"G4JNT", "IO91", 23}, 1625.0, -26.0, 1.4);
    const auto audio = BuildSlot(signals, 71, 8);
    WsprHashTable hashes;
    WsprDecoderOptions options;
    options.wspr15 = true;
    const auto decodes = DecodeWsprSlot(audio, hashes, options);
    for (const auto& d : decodes) {
        std::cout << d.centerHz << " Hz  snr " << d.snrDb << "  dt " << d.dtSeconds << "  " << d.message.callsign << " " << d.message.locator << " "
                  << d.message.powerDbm << "\n";
    }
    auto find = [&](const std::string& call) -> const WsprSlotDecode* {
        for (const auto& d : decodes) if (d.message.callsign == call) return &d;
        return nullptr;
    };
    REQUIRE(find("K1JT"));
    REQUIRE(find("W9XYZ"));
    REQUIRE(find("G4JNT"));
    CHECK(std::abs(find("K1JT")->centerHz - 1597.0) < 0.5);
    CHECK(std::abs(find("W9XYZ")->centerHz - 1612.5) < 0.5);
    CHECK(std::abs(find("K1JT")->dtSeconds - 0.1) < 1.0);
    CHECK(find("K1JT")->message.powerDbm == 37);
}

TEST_CASE("WSPR deep decode finds a known station that normal decoding misses", "[wspr][slow]") {
    // A signal just below what the Fano decoder manages (found by trying seeds); deep decode, which needs the station to have been
    // heard before, still pulls it out.
    std::vector<std::tuple<WsprMessage, double, double, double>> signals;
    signals.emplace_back(WsprMessage{"W9XYZ", "EN50", 30}, 1500.0, -31.0, 1.0);
    const auto audio = BuildSlot(signals, 17);
    WsprHashTable hashes;
    WsprDecoderOptions options;
    CHECK(DecodeWsprSlot(audio, hashes, options).empty());

    options.osdDepth = 3;
    CHECK(DecodeWsprSlot(audio, hashes, options).empty());   // never heard of: deep decode refuses to guess

    hashes.Remember("W9XYZ", "EN50");
    const auto deep = DecodeWsprSlot(audio, hashes, options);
    REQUIRE(deep.size() == 1);
    CHECK(deep[0].message.callsign == "W9XYZ");
    CHECK(deep[0].message.powerDbm == 30);
    CHECK(deep[0].deepDecode);
}
