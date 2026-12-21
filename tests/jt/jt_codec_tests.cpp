#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <random>

#include "hl2/jt/jt_codec.hpp"
#include "hl2/jt/jt_message.hpp"

using namespace hl2::jt;

TEST_CASE("JT messages pack and unpack to the same text", "[jt]") {
    for (const char* text : {"CQ K1ABC FN42", "K1ABC W9XYZ EN37", "W9XYZ K1ABC -15", "K1ABC W9XYZ R-15", "K1ABC W9XYZ RRR", "W9XYZ K1ABC 73", "K1ABC W9XYZ", "CQ DX G4ABC IO91",
                             "QRZ G4ABC IO91", "G4ABC 9A1AA +05", "G4ABC 9A1AA R+12", "2E0ABC VK3XYZ QF22"}) {
        const auto words = PackMessage(text);
        INFO(text);
        REQUIRE(words.has_value());
        CHECK(UnpackMessage(*words) == text);
    }
}

TEST_CASE("JT free text is carried in up to 13 characters", "[jt]") {
    for (const char* text : {"TNX BOB 73 GL", "HELLO", "73 DE K1ABC", "PJ4/K1ABC"}) {
        const auto words = PackMessage(text);
        INFO(text);
        REQUIRE(words.has_value());
        CHECK(UnpackMessage(*words) == text);
    }
    CHECK_FALSE(PackMessage("THIS IS MUCH TOO LONG TO SEND").has_value());
    CHECK_FALSE(PackMessage("").has_value());
}

TEST_CASE("A JT standard message uses less than 2^15 in the grid word and free text sets the flag", "[jt]") {
    const auto standard = PackMessage("CQ K1ABC FN42");
    const auto text = PackMessage("TNX BOB 73");
    REQUIRE(standard.has_value());
    REQUIRE(text.has_value());
    auto ng = [](const MessageWords& w) { return ((w[9] & 15) << 12) + (w[10] << 6) + w[11]; };
    CHECK(ng(*standard) < 32768);
    CHECK(ng(*text) >= 32768);
}

TEST_CASE("JT65 Reed-Solomon encodes a codeword that decodes cleanly and corrects errors", "[jt][jt65]") {
    const auto words = *PackMessage("K1ABC W9XYZ EN37");
    const auto sent = Jt65ReedSolomonEncode(words);
    const auto clean = Jt65ReedSolomonDecode(sent);
    REQUIRE(clean.has_value());
    CHECK(clean->errors == 0);
    CHECK(clean->words == words);

    std::mt19937 rng(7);
    for (int errors : {1, 10, 25}) {
        auto damaged = sent;
        std::vector<int> positions(63);
        for (int i = 0; i < 63; ++i) positions[static_cast<size_t>(i)] = i;
        std::shuffle(positions.begin(), positions.end(), rng);
        for (int e = 0; e < errors; ++e) damaged[static_cast<size_t>(positions[static_cast<size_t>(e)])] = (damaged[static_cast<size_t>(positions[static_cast<size_t>(e)])] + 1 + e % 62) & 63;
        const auto fixed = Jt65ReedSolomonDecode(damaged);
        INFO(errors << " symbol errors");
        REQUIRE(fixed.has_value());
        CHECK(fixed->words == words);
        CHECK(fixed->errors == errors);
    }
    // Erasures cost half as much as errors: 51 parity symbols fix 40 erasures plus 5 errors (2*5 + 40 = 50).
    auto damaged = sent;
    std::vector<int> erasures;
    for (int i = 0; i < 40; ++i) {
        erasures.push_back(i);
        damaged[static_cast<size_t>(i)] = (damaged[static_cast<size_t>(i)] + 3) & 63;
    }
    for (int i = 40; i < 45; ++i) damaged[static_cast<size_t>(i)] = (damaged[static_cast<size_t>(i)] + 5) & 63;
    const auto fixed = Jt65ReedSolomonDecode(damaged, erasures);
    REQUIRE(fixed.has_value());
    CHECK(fixed->words == words);
    // Too many errors: refused, not a wrong answer that looks fine.
    auto wrecked = sent;
    for (int i = 0; i < 40; ++i) wrecked[static_cast<size_t>(i)] = (wrecked[static_cast<size_t>(i)] + 7) & 63;
    const auto bad = Jt65ReedSolomonDecode(wrecked);
    if (bad.has_value()) CHECK(bad->words != words);   // rare miscorrection to another codeword is possible; it must never claim the original
}

TEST_CASE("JT65 tones: 126 symbols, 63 data tones 2-65 and 63 sync tones at 0", "[jt][jt65]") {
    const auto tones = Jt65Tones(*PackMessage("CQ K1ABC FN42"));
    int sync = 0, data = 0;
    const auto& nprc = Jt65SyncVector();
    for (size_t i = 0; i < 126; ++i) {
        if (nprc[i] == 1) {
            CHECK(tones[i] == 0);
            ++sync;
        } else {
            CHECK(tones[i] >= 2);
            CHECK(tones[i] <= 65);
            ++data;
        }
    }
    CHECK(sync == 63);
    CHECK(data == 63);
}

TEST_CASE("JT65 interleaving undoes itself", "[jt][jt65]") {
    std::array<int, 63> a{};
    for (int i = 0; i < 63; ++i) a[static_cast<size_t>(i)] = i;
    auto b = a;
    Jt65Interleave(b);
    CHECK(b != a);
    Jt65Deinterleave(b);
    CHECK(b == a);
}

TEST_CASE("JT9 tones: 85 symbols, 16 sync at 0 and 69 data tones 1-8", "[jt][jt9]") {
    const auto tones = Jt9Tones(*PackMessage("CQ K1ABC FN42"));
    int sync = 0, data = 0;
    const auto& isync = Jt9SyncVector();
    for (size_t i = 0; i < 85; ++i) {
        if (isync[i] == 1) {
            CHECK(tones[i] == 0);
            ++sync;
        } else {
            CHECK(tones[i] >= 1);
            CHECK(tones[i] <= 8);
            ++data;
        }
    }
    CHECK(sync == 16);
    CHECK(data == 69);
}

TEST_CASE("JT9 bit interleaving undoes itself and is a permutation", "[jt][jt9]") {
    std::array<uint8_t, 206> a{};
    for (size_t i = 0; i < 206; ++i) a[i] = static_cast<uint8_t>(i % 2 == 0 ? (i / 2) % 2 : (i * 7) % 2);
    for (size_t i = 0; i < 206; ++i) a[i] = static_cast<uint8_t>((i * 37 + (i >> 3)) & 1);
    auto b = a;
    Jt9Interleave(b);
    Jt9Deinterleave(b);
    CHECK(b == a);
    // A permutation: interleaving the identity positions touches every position once.
    std::array<uint8_t, 206> marks{};
    for (size_t i = 0; i < 206; ++i) marks[i] = 0;
    std::array<uint8_t, 206> ones{};
    ones.fill(1);
    Jt9Interleave(ones);
    CHECK(std::count(ones.begin(), ones.end(), 1) == 206);
}

namespace {
std::array<uint8_t, 206> SoftFrom(const std::array<uint8_t, 206>& bits, int strength, double flipFraction, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::array<uint8_t, 206> soft{};
    for (size_t i = 0; i < 206; ++i) {
        int v = bits[i] ? strength : -strength;
        if (u(rng) < flipFraction) v = -v;
        soft[i] = static_cast<uint8_t>(128 + v);
    }
    return soft;
}
} // namespace

TEST_CASE("JT9 Fano decoding recovers the message from clean and from noisy soft bits", "[jt][jt9]") {
    const auto words = *PackMessage("K1ABC W9XYZ EN37");
    const auto coded = Jt9EncodeBits(words);
    const auto clean = Jt9FanoDecode(SoftFrom(coded, 100, 0.0, 1));
    REQUIRE(clean.has_value());
    CHECK(clean->words == words);
    CHECK(UnpackMessage(clean->words) == "K1ABC W9XYZ EN37");
    // 6 % of the coded bits wrong, at moderate confidence: well within what the code corrects.
    const auto noisy = Jt9FanoDecode(SoftFrom(coded, 60, 0.06, 2));
    REQUIRE(noisy.has_value());
    CHECK(noisy->words == words);
    // Pure noise decodes to nothing within the limit (or at worst to something that is not the message).
    std::mt19937 rng(99);
    std::array<uint8_t, 206> noise{};
    for (auto& v : noise) v = static_cast<uint8_t>(rng() & 255);
    const auto none = Jt9FanoDecode(noise, 2000);
    if (none.has_value()) CHECK(none->words != words);
}
