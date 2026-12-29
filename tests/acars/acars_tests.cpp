#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

#include "hl2/acars/decoder.hpp"

TEST_CASE("ACARS decodes a message from the radio samples", "[acars]") {
    const auto odd = [](char c) { return static_cast<std::uint8_t>(std::popcount(static_cast<unsigned>(c)) % 2 ? c : c | 0x80); };
    std::vector<std::uint8_t> body;
    for (const char c : std::string("2.G-ABCD\x15H11\x02M01ABA0123HELLO WORLD\x03")) body.push_back(odd(c));
    const std::uint16_t sum = hl2::acars::CheckSum(body);
    std::vector<std::uint8_t> bytes(16, 0xFF);   // the carrier and bit clock run up first
    for (const char c : std::string("+*\x16\x16\x01")) bytes.push_back(odd(c));
    bytes.insert(bytes.end(), body.begin(), body.end());
    bytes.push_back(static_cast<std::uint8_t>(sum & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(sum >> 8));
    bytes.insert(bytes.end(), 8, 0x7F);

    std::vector<hl2::protocol2::IqSampleF> iq;
    int previous = 1;
    double phase = 0.0;
    for (const std::uint8_t byte : bytes)
        for (int k = 0; k < 8; ++k) {
            const int bit = (byte >> k) & 1;
            const double tone = bit == previous ? 2400.0 : 1200.0;
            previous = bit;
            for (int s = 0; s < 80; ++s) {   // 192 kHz / 2400 bit/s
                phase += 2.0 * std::numbers::pi * tone / 192000.0;
                const auto level = static_cast<float>(0.3 * (1.0 + 0.8 * std::sin(phase)));
                iq.push_back({level, 0.0f});
            }
        }

    hl2::acars::Decoder decoder;
    std::vector<hl2::acars::Message> messages;
    for (std::size_t at = 0; at < iq.size(); at += 1000) decoder.Feed({iq.data() + at, std::min<std::size_t>(1000, iq.size() - at)}, messages);
    REQUIRE(messages.size() == 1);
    CHECK(messages[0].aircraft == "G-ABCD");
    CHECK(messages[0].label == "H1");
    CHECK(messages[0].text == "M01ABA0123HELLO WORLD");
}
