#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <span>

#include "hl2/freedv/freedv_resampler.hpp"
#include "hl2/jt/jt_modem.hpp"

using namespace hl2::jt;

namespace {
// A minute of 12 kHz audio: Gaussian noise whose power in 2500 Hz is `noiseDb` below a unit sine's, and each signal (a unit sine scaled by `amplitude`) starting at 1.0 s + dt.
std::vector<float> Minute(const std::vector<std::pair<std::vector<float>, double>>& signals, double snrDb, unsigned seed, double dt = 0.0) {
    std::vector<float> x(static_cast<size_t>(60 * kJtSampleRate), 0.0f);
    std::mt19937 rng(seed);
    const double sigma = std::sqrt(1.2 / std::pow(10.0, snrDb / 10.0));
    std::normal_distribution<double> n(0.0, sigma);
    for (float& v : x) v = static_cast<float>(n(rng));
    for (const auto& [audio, gain] : signals) {
        const size_t start = static_cast<size_t>((1.0 + dt) * kJtSampleRate);
        for (size_t i = 0; i < audio.size() && start + i < x.size(); ++i) x[start + i] += static_cast<float>(gain) * audio[i];
    }
    return x;
}

bool Has(const std::vector<JtDecode>& r, const std::string& message) {
    for (const auto& d : r) {
        if (d.message == message) return true;
    }
    return false;
}
} // namespace

TEST_CASE("JT9 decodes a clean synthetic signal with the right frequency and time", "[jt][jt9][modem]") {
    const auto tones = Jt9Tones(*PackMessage("K1ABC W9XYZ EN37"));
    const auto audio = GenerateJt9Audio(tones, 1500.0);
    const auto result = DecodeJt9Minute(Minute({{audio, 1.0}}, 60.0, 1));
    REQUIRE(result.size() == 1);
    CHECK(result[0].message == "K1ABC W9XYZ EN37");
    CHECK(std::abs(result[0].frequencyHz - 1500.0) < 0.6);
    CHECK(std::abs(result[0].dtSeconds) < 0.1);
}

TEST_CASE("JT9 decodes weak signals, two at once, and an early or late start", "[jt][jt9][modem]") {
    const auto a = GenerateJt9Audio(Jt9Tones(*PackMessage("CQ K1ABC FN42")), 1100.0);
    const auto b = GenerateJt9Audio(Jt9Tones(*PackMessage("G4ABC W9XYZ -12")), 1900.0);
    const auto result = DecodeJt9Minute(Minute({{a, 1.0}, {b, 1.0}}, 10.0, 2, 0.4));
    CHECK(Has(result, "CQ K1ABC FN42"));
    CHECK(Has(result, "G4ABC W9XYZ -12"));
    const auto weak = DecodeJt9Minute(Minute({{a, 1.0}}, -20.0, 3, -0.8));
    CHECK(Has(weak, "CQ K1ABC FN42"));
}

TEST_CASE("JT9 finds nothing in noise", "[jt][jt9][modem]") {
    for (unsigned seed : {11u, 12u, 13u}) {
        const auto result = DecodeJt9Minute(Minute({}, 0.0, seed));
        CHECK(result.empty());
    }
}

TEST_CASE("JT65 decodes a clean synthetic signal with the right frequency and time", "[jt][jt65][modem]") {
    const auto tones = Jt65Tones(*PackMessage("K1ABC W9XYZ EN37"));
    const auto audio = GenerateJt65Audio(tones, 1500.0);
    const auto result = DecodeJt65Minute(Minute({{audio, 1.0}}, 60.0, 1));
    REQUIRE(result.size() == 1);
    CHECK(result[0].message == "K1ABC W9XYZ EN37");
    CHECK(std::abs(result[0].frequencyHz - 1500.0) < 0.8);
    CHECK(std::abs(result[0].dtSeconds) < 0.1);
}

TEST_CASE("JT65 decodes weak signals and two at once", "[jt][jt65][modem]") {
    const auto a = GenerateJt65Audio(Jt65Tones(*PackMessage("CQ K1ABC FN42")), 1100.0);
    const auto b = GenerateJt65Audio(Jt65Tones(*PackMessage("G4ABC W9XYZ -12")), 1900.0);
    const auto result = DecodeJt65Minute(Minute({{a, 1.0}, {b, 1.0}}, 10.0, 2, 0.3));
    CHECK(Has(result, "CQ K1ABC FN42"));
    CHECK(Has(result, "G4ABC W9XYZ -12"));
    const auto weak = DecodeJt65Minute(Minute({{a, 1.0}}, -18.0, 3));
    CHECK(Has(weak, "CQ K1ABC FN42"));
}

TEST_CASE("JT65 finds nothing in noise", "[jt][jt65][modem]") {
    for (unsigned seed : {21u, 22u, 23u}) {
        const auto result = DecodeJt65Minute(Minute({}, 0.0, seed));
        CHECK(result.empty());
    }
}



TEST_CASE("JT65B and JT65C decode too (wider tone spacing)", "[jt][jt65][modem]") {
    for (int m : {2, 4}) {
        const auto audio = GenerateJt65Audio(Jt65Tones(*PackMessage("K1ABC W9XYZ EN37")), 1000.0, kJtSampleRate, m);
        JtDecodeOptions options;
        options.jt65ToneMultiplier = m;
        const auto result = DecodeJt65Minute(Minute({{audio, 1.0}}, 0.0, 31), options);
        INFO("multiplier " << m);
        REQUIRE(result.size() == 1);
        CHECK(result[0].message == "K1ABC W9XYZ EN37");
    }
    // The A decoder does not decode a B signal.
    const auto b = GenerateJt65Audio(Jt65Tones(*PackMessage("K1ABC W9XYZ EN37")), 1000.0, kJtSampleRate, 2);
    CHECK(DecodeJt65Minute(Minute({{b, 1.0}}, 0.0, 32)).empty());
}


// Real recordings from WSJT-X's own sample files (https://github.com/WSJTX/wsjtx/tree/master/samples). Set HL2_JT_SAMPLES to the folder that holds jt9_130418_1742.wav
// (JT9, 12 kHz 16-bit) and jt65b_DL7UAE_040308_002400.wav (JT65B off the air, 11025 Hz 8-bit).
namespace {
std::vector<unsigned char> ReadFile(const std::string& path) {
    std::vector<unsigned char> bytes;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return bytes;
    unsigned char buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) bytes.insert(bytes.end(), buf, buf + n);
    std::fclose(f);
    return bytes;
}
} // namespace

TEST_CASE("Real WSJT-X recordings decode [sample]", "[jt][sample]") {
    const char* dir = std::getenv("HL2_JT_SAMPLES");
    if (!dir) SKIP("HL2_JT_SAMPLES is not set");
    const std::string base = dir;
    {   // JT9: four stations in one minute
        const auto bytes = ReadFile(base + "/jt9_130418_1742.wav");
        REQUIRE(bytes.size() > 44);
        std::vector<float> audio;
        for (size_t i = 44; i + 1 < bytes.size(); i += 2) audio.push_back(static_cast<int16_t>(bytes[i] | (bytes[i + 1] << 8)) / 32768.0f);
        const auto r = DecodeJt9Minute(audio);
        for (const auto& d : r) INFO("JT9 " << d.message << " f=" << d.frequencyHz << " dt=" << d.dtSeconds << " snr=" << d.snrDb);
        CHECK(Has(r, "K1JT N5KDV EM41"));
        CHECK(Has(r, "G7CNF N4HFA EL89"));
        CHECK(Has(r, "JA1KAU PD0JAC -23"));
        CHECK(Has(r, "TF3G N7MQ CN84"));
        CHECK(r.size() == 4);   // and nothing else
    }
    {   // JT65B, an off-air recording (8-bit, 11025 Hz: resampled to 12 kHz first)
        const auto bytes = ReadFile(base + "/jt65b_DL7UAE_040308_002400.wav");
        REQUIRE(bytes.size() > 44);
        std::vector<float> in;
        for (size_t i = 44; i < bytes.size(); ++i) in.push_back((static_cast<int>(bytes[i]) - 128) / 128.0f);
        hl2::freedv::Resampler resampler(11025, 12000);
        std::vector<float> audio;
        resampler.Process(std::span<const float>(in.data(), in.size()), audio);
        JtDecodeOptions options;
        options.jt65ToneMultiplier = 2;
        const auto r = DecodeJt65Minute(audio, options);
        CHECK(Has(r, "K1JT DL7UAE JO62"));
        CHECK(r.size() == 1);
        // As JT65A (the wrong submode) and JT65C there is nothing.
        CHECK(DecodeJt65Minute(audio).empty());
        options.jt65ToneMultiplier = 4;
        CHECK(DecodeJt65Minute(audio, options).empty());
    }
}
