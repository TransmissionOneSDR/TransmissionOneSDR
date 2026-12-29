#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <string>
#include <vector>

#include "hl2/ais/decoder.hpp"

using Catch::Approx;

namespace {

// The bytes of an !AIVDM payload (the published way of writing AIS messages as text).
std::vector<std::uint8_t> Payload(const std::string& text) {
    std::vector<std::uint8_t> bytes((text.size() * 6 + 7) / 8, 0);
    std::size_t bit = 0;
    for (const char c : text) {
        int v = c - 48;
        if (v > 40) v -= 8;
        for (int k = 5; k >= 0; --k, ++bit) bytes[bit / 8] |= static_cast<std::uint8_t>(((v >> k) & 1) << (7 - bit % 8));
    }
    return bytes;
}

// What a ship's transmitter sends: training bits, flag, the message with its check sum and stuffed zeros, flag; NRZI, on an FM carrier.
std::vector<hl2::protocol2::IqSampleF> Transmit(std::vector<std::uint8_t> bytes, double offsetHz) {
    const std::uint16_t sum = hl2::ais::CheckSum(bytes);
    bytes.push_back(static_cast<std::uint8_t>(sum & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(sum >> 8));
    std::vector<int> bits;
    for (int i = 0; i < 40; ++i) bits.push_back((i / 2) % 2);
    const auto flag = [&] { for (const int b : {0, 1, 1, 1, 1, 1, 1, 0}) bits.push_back(b); };
    flag();
    int ones = 0;
    for (const std::uint8_t byte : bytes)
        for (int k = 0; k < 8; ++k) {
            const int b = (byte >> k) & 1;
            bits.push_back(b);
            ones = b ? ones + 1 : 0;
            if (ones == 5) bits.push_back(0), ones = 0;
        }
    flag();
    for (int i = 0; i < 40; ++i) bits.push_back(i % 2);
    std::vector<hl2::protocol2::IqSampleF> iq;
    bool level = false;
    double phase = 0.0;
    for (const int b : bits) {
        if (!b) level = !level;
        for (int k = 0; k < 20; ++k) {
            phase += 2.0 * std::numbers::pi * (offsetHz + (level ? 2400.0 : -2400.0)) / 192000.0;
            iq.push_back({static_cast<float>(0.5 * std::cos(phase)), static_cast<float>(0.5 * std::sin(phase))});
        }
    }
    return iq;
}

const std::string kPosition = "177KQJ5000G?tO`K>RA1wUbN0TKH";

} // namespace

TEST_CASE("AIS reads a published position message", "[ais]") {
    hl2::ais::Decoder decoder;
    REQUIRE(decoder.Message(Payload(kPosition), 1.0));
    const auto ships = decoder.Snapshot(2.0);
    REQUIRE(ships.size() == 1);
    CHECK(ships[0].mmsi == 477553000u);
    REQUIRE(ships[0].hasPosition);
    CHECK(ships[0].latitude == Approx(47.5828).margin(0.001));
    CHECK(ships[0].longitude == Approx(-122.3458).margin(0.001));
    CHECK(ships[0].speedKt == Approx(0.0));
    CHECK(decoder.Snapshot(1000.0).empty());
}

TEST_CASE("AIS decodes a transmission on either channel, whichever way round the I/Q is", "[ais]") {
    for (const double offset : {-25000.0, 25000.0, 25200.0}) {
        hl2::ais::Decoder decoder;
        const auto iq = Transmit(Payload(kPosition), offset);
        for (std::size_t at = 0; at < iq.size(); at += 700) decoder.Feed({iq.data() + at, std::min<std::size_t>(700, iq.size() - at)}, 1.0);
        CHECK(decoder.Messages() == 1);
    }
}
